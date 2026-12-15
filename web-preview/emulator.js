// Minimal browser front end for web-preview/emulator/firmware.{js,wasm,data}.
//
// The module exports one framebuffer, its rotation, and input injection. This
// file owns the canvas, converts pointer/touch coordinates to logical panel
// pixels and feeds the firmware. It has no device code and no dependencies.

(function () {
  var PANEL_W = 800;
  var PANEL_H = 480;

  // SDL scancodes the simulator's HalGPIO maps to the X4 Pro page keys.
  var SCANCODE = {
    up: 82,
    down: 81,
  };

  function boot(mount, options) {
    options = options || {};
    if (!self.crossOriginIsolated) {
      return Promise.reject(
        new Error(
          "This page is not cross-origin isolated, so the threaded WebAssembly build cannot start. " +
            "Serve it with web-preview/serve.py (it sends COOP/COEP headers).",
        ),
      );
    }

    var canvas = document.createElement("canvas");
    canvas.setAttribute("role", "img");
    canvas.setAttribute("aria-label", "CrossPoint firmware running in the browser");
    canvas.tabIndex = 0;
    mount.appendChild(canvas);
    var ctx = canvas.getContext("2d");

    var off = document.createElement("canvas");
    off.width = PANEL_W;
    off.height = PANEL_H;
    var offCtx = off.getContext("2d");
    var image = offCtx.createImageData(PANEL_W, PANEL_H);
    var rgba = image.data;

    var logicalW = PANEL_H;
    var logicalH = PANEL_W;
    var rotation = 90;
    var Module = null;
    var framePtr = 0;
    var consumeDirty, frameRotation, injectTouch, injectKey;
    var painted = false;

    function sizeCanvas() {
      var rect = canvas.getBoundingClientRect();
      var dpr = window.devicePixelRatio || 1;
      var w = Math.max(1, Math.round(rect.width * dpr));
      var h = Math.max(1, Math.round(rect.height * dpr));
      if (canvas.width !== w || canvas.height !== h) {
        canvas.width = w;
        canvas.height = h;
      }
      ctx.imageSmoothingEnabled = true;
      ctx.imageSmoothingQuality = "high";
    }

    new ResizeObserver(function () {
      sizeCanvas();
      if (Module && painted) paint();
    }).observe(canvas);

    function fit() {
      var scale = Math.min(canvas.width / logicalW, canvas.height / logicalH);
      return {
        scale: scale,
        x: (canvas.width - logicalW * scale) / 2,
        y: (canvas.height - logicalH * scale) / 2,
      };
    }

    function paint() {
      var heap = Module.HEAPU32;
      var base = framePtr >> 2;
      for (var i = 0, n = PANEL_W * PANEL_H; i < n; i++) {
        var argb = heap[base + i];
        var o = i << 2;
        rgba[o] = (argb >> 16) & 0xff;
        rgba[o + 1] = (argb >> 8) & 0xff;
        rgba[o + 2] = argb & 0xff;
        rgba[o + 3] = 0xff;
      }
      offCtx.putImageData(image, 0, 0);

      var deg = frameRotation();
      if (deg !== rotation) {
        rotation = deg;
        var portrait = deg === 90 || deg === 270;
        logicalW = portrait ? PANEL_H : PANEL_W;
        logicalH = portrait ? PANEL_W : PANEL_H;
      }
      sizeCanvas();
      var box = fit();

      ctx.setTransform(1, 0, 0, 1, 0, 0);
      ctx.fillStyle = "#faf9f6";
      ctx.fillRect(0, 0, canvas.width, canvas.height);
      ctx.save();
      ctx.translate(
        box.x + (logicalW * box.scale) / 2,
        box.y + (logicalH * box.scale) / 2,
      );
      ctx.rotate((rotation * Math.PI) / 180);
      ctx.scale(box.scale, box.scale);
      ctx.drawImage(off, -PANEL_W / 2, -PANEL_H / 2);
      ctx.restore();

      if (!painted) {
        painted = true;
        if (options.onFirstFrame) options.onFirstFrame();
      }
    }

    function frame() {
      if (consumeDirty && consumeDirty()) paint();
      requestAnimationFrame(frame);
    }

    function toPanel(event) {
      var rect = canvas.getBoundingClientRect();
      var box = fit();
      var cx = ((event.clientX - rect.left) * canvas.width) / rect.width;
      var cy = ((event.clientY - rect.top) * canvas.height) / rect.height;
      var x = Math.round((cx - box.x) / box.scale);
      var y = Math.round((cy - box.y) / box.scale);
      return [
        Math.max(0, Math.min(logicalW - 1, x)),
        Math.max(0, Math.min(logicalH - 1, y)),
      ];
    }

    var pointerId = null;
    canvas.addEventListener("pointerdown", function (e) {
      if (!injectTouch || pointerId !== null || !e.isPrimary) return;
      canvas.focus({ preventScroll: true });
      e.preventDefault();
      pointerId = e.pointerId;
      canvas.setPointerCapture(e.pointerId);
      var p = toPanel(e);
      injectTouch(0, p[0], p[1]);
    });
    canvas.addEventListener("pointermove", function (e) {
      if (pointerId !== e.pointerId) return;
      e.preventDefault();
      var p = toPanel(e);
      injectTouch(1, p[0], p[1]);
    });
    function lift(e) {
      if (pointerId !== e.pointerId) return;
      pointerId = null;
      e.preventDefault();
      var p = toPanel(e);
      injectTouch(2, p[0], p[1]);
    }
    canvas.addEventListener("pointerup", lift);
    canvas.addEventListener("pointercancel", lift);

    function hasFocus() {
      var a = document.activeElement;
      return a === canvas || (a !== mount && mount.contains(a));
    }

    var KEYS = {
      ArrowDown: SCANCODE.down,
      ArrowUp: SCANCODE.up,
    };

    function keyHandler(down) {
      return function (e) {
        var sc = KEYS[e.code] || KEYS[e.key];
        if (!sc || !injectKey || !hasFocus()) return;
        e.preventDefault();
        if (down && e.repeat) return;
        injectKey(sc, down ? 1 : 0);
      };
    }
    window.addEventListener("keydown", keyHandler(true));
    window.addEventListener("keyup", keyHandler(false));

    function bindButton(el, scancode) {
      var held = false;
      var press = function (e) {
        if (held || !injectKey) return;
        e.preventDefault();
        held = true;
        if (el.setPointerCapture) el.setPointerCapture(e.pointerId);
        injectKey(scancode, 1);
      };
      var release = function (e) {
        if (!held || !injectKey) return;
        e.preventDefault();
        held = false;
        injectKey(scancode, 0);
      };
      el.addEventListener("pointerdown", press);
      el.addEventListener("pointerup", release);
      el.addEventListener("pointercancel", release);
      el.addEventListener("pointerleave", release);
    }

    function swipeBack() {
      if (!injectTouch) return;
      var y = Math.round(logicalH / 2);
      var steps = 8;
      var from = Math.round(logicalW * 0.05);
      var to = Math.round(logicalW * 0.55);
      injectTouch(0, from, y);
      for (var i = 1; i <= steps; i++) {
        injectTouch(1, Math.round(from + ((to - from) * i) / steps), y);
      }
      injectTouch(2, to, y);
    }

    return new Promise(function (resolve, reject) {
      var script = document.createElement("script");
      script.src = "emulator/firmware.js";
      script.onerror = function () {
        reject(new Error("Could not load emulator/firmware.js (run web-preview/build/build.py first)"));
      };
      script.onload = function () {
        if (typeof createFirmware !== "function") {
          reject(new Error("emulator/firmware.js did not define createFirmware"));
          return;
        }
        createFirmware({
          locateFile: function (path) {
            return "emulator/" + path;
          },
          print: function (t) {
            console.log("[device]", t);
          },
          printErr: function (t) {
            console.warn("[device]", t);
          },
        })
          .then(function (mod) {
            Module = mod;
            framePtr = mod.cwrap("firmware_frame_ptr", "number", [])();
            consumeDirty = mod.cwrap("firmware_consume_dirty", "number", []);
            frameRotation = mod.cwrap("firmware_frame_rotation", "number", []);
            injectTouch = mod.cwrap("firmware_touch", null, ["number", "number", "number"]);
            injectKey = mod.cwrap("firmware_key", null, ["number", "number"]);

            sizeCanvas();
            requestAnimationFrame(frame);
            resolve({
              canvas: canvas,
              bindButton: bindButton,
              swipeBack: swipeBack,
              scancodes: SCANCODE,
            });
          })
          .catch(reject);
      };
      document.head.appendChild(script);
    });
  }

  window.FirmwarePreview = { boot: boot };
})();

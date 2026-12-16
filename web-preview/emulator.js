// Minimal browser front end for web-preview/emulator/firmware.{js,wasm,data}.
//
// The module exports one framebuffer, its rotation, input injection and a
// persistent virtual SD card backed by IndexedDB. This file owns the canvas,
// converts pointer/touch coordinates to logical panel pixels and feeds the
// firmware. It has no device code and no dependencies.

(function () {
  var PANEL_W = 800;
  var PANEL_H = 480;

  // SDL scancodes the simulator's HalGPIO maps to the X4 Pro keys and touch key.
  var SCANCODE = {
    back: 41,
    confirm: 40,
    left: 80,
    right: 79,
    up: 82,
    down: 81,
    power: 19,
    home: 11,
  };

  var SD_ROOT = "/fs_";
  var SD_SEED = "/fs_seed";
  var SD_SEED_MARKER = "crosspoint-webpreview-sd-seeded-v1";

  function fsJoin(parent, name) {
    return parent === "/" ? "/" + name : parent + "/" + name;
  }

  function fsHas(FS, path) {
    return FS.analyzePath(path).exists;
  }

  function fsRemoveTree(FS, path) {
    if (!fsHas(FS, path)) return;
    var stat = FS.lstat(path);
    if (FS.isDir(stat.mode)) {
      FS.readdir(path).forEach(function (name) {
        if (name !== "." && name !== "..") fsRemoveTree(FS, fsJoin(path, name));
      });
      FS.rmdir(path);
    } else {
      FS.unlink(path);
    }
  }

  function fsCopyTree(FS, source, destination) {
    var stat = FS.lstat(source);
    if (FS.isDir(stat.mode)) {
      if (!fsHas(FS, destination)) FS.mkdir(destination);
      FS.readdir(source).forEach(function (name) {
        if (name !== "." && name !== "..") {
          fsCopyTree(FS, fsJoin(source, name), fsJoin(destination, name));
        }
      });
    } else {
      FS.writeFile(destination, FS.readFile(source));
    }
  }

  function hasSeedMarker() {
    try {
      return window.localStorage.getItem(SD_SEED_MARKER) === "1";
    } catch (err) {
      return false;
    }
  }

  function markSeeded() {
    try {
      window.localStorage.setItem(SD_SEED_MARKER, "1");
    } catch (err) {
      // Private browsing may reject localStorage; IndexedDB still works for the session.
    }
  }

  // IDBFS with autoPersist batches writes behind setTimeout(0), so wait until
  // its queued persistence pass has drained before starting firmware or
  // reporting a file operation complete.
  function waitForPersist(mount) {
    return new Promise(function (resolve) {
      var checks = 0;
      function poll() {
        if (!mount || !mount.idbPersistState || ++checks > 3000) {
          resolve();
          return;
        }
        setTimeout(poll, 10);
      }
      setTimeout(poll, 0);
    });
  }

  function initVirtualSd(mod) {
    var FS = mod.FS;
    if (!FS || !FS.filesystems || !FS.filesystems.IDBFS) {
      return Promise.reject(new Error("Persistent browser storage is not available"));
    }
    try {
      if (!fsHas(FS, SD_ROOT)) FS.mkdir(SD_ROOT);
      FS.mount(FS.filesystems.IDBFS, { autoPersist: true }, SD_ROOT);
    } catch (err) {
      return Promise.reject(err);
    }
    var mount = FS.lookupPath(SD_ROOT, { follow_mount: false }).node.mounted;
    return new Promise(function (resolve, reject) {
      FS.syncfs(true, function (err) {
        if (err) {
          reject(err);
          return;
        }
        var seeded = false;
        try {
          var entries = FS.readdir(SD_ROOT).filter(function (name) {
            return name !== "." && name !== "..";
          });
          if (!hasSeedMarker() && entries.length === 0 && fsHas(FS, SD_SEED)) {
            fsCopyTree(FS, SD_SEED, SD_ROOT);
            seeded = true;
          }
          if (fsHas(FS, SD_SEED)) fsRemoveTree(FS, SD_SEED);
        } catch (seedErr) {
          reject(seedErr);
          return;
        }
        waitForPersist(mount).then(function () {
          if (seeded || !hasSeedMarker()) markSeeded();
          resolve(mount);
        }, reject);
      });
    });
  }

  function validateName(name) {
    if (!name) throw new Error("Name cannot be empty");
    if (name === "." || name === "..") throw new Error("Name is reserved");
    if (/[/\\\0]/.test(name)) throw new Error("Name cannot contain / or \\");
    return name;
  }

  function userPathToFs(path) {
    if (!path || path === "/") return SD_ROOT;
    if (path.charAt(0) !== "/") throw new Error("Path must start with /");
    var parts = path.split("/").filter(function (part) {
      return part.length > 0;
    });
    for (var i = 0; i < parts.length; i++) {
      validateName(parts[i]);
    }
    return SD_ROOT + "/" + parts.join("/");
  }

  function fsPathToUser(path) {
    if (path === SD_ROOT) return "/";
    if (path.indexOf(SD_ROOT + "/") !== 0) throw new Error("Path is outside the SD card");
    return path.slice(SD_ROOT.length);
  }

  function makeFsApi(mod, mount) {
    var FS = mod.FS;

    function list(path) {
      var fsPath = userPathToFs(path);
      var stat = FS.stat(fsPath);
      if (!FS.isDir(stat.mode)) throw new Error("Not a directory: " + path);
      var entries = [];
      FS.readdir(fsPath).forEach(function (name) {
        if (name === "." || name === "..") return;
        var childFsPath = fsJoin(fsPath, name);
        var childStat;
        try {
          childStat = FS.stat(childFsPath);
        } catch (err) {
          return;
        }
        entries.push({
          name: name,
          path: fsPathToUser(childFsPath),
          isDir: FS.isDir(childStat.mode),
          size: FS.isFile(childStat.mode) ? childStat.size : 0,
          mtime: childStat.mtime ? childStat.mtime.getTime() : 0,
        });
      });
      entries.sort(function (a, b) {
        if (a.isDir !== b.isDir) return a.isDir ? -1 : 1;
        return a.name.localeCompare(b.name, undefined, { numeric: true, sensitivity: "base" });
      });
      return entries;
    }

    return {
      root: "/",
      list: list,
      readFile: function (path) {
        return FS.readFile(userPathToFs(path));
      },
      writeFile: function (path, data) {
        var target = userPathToFs(path);
        var bytes = data instanceof Uint8Array ? data : new Uint8Array(data);
        FS.writeFile(target, bytes);
        return waitForPersist(mount);
      },
      mkdir: function (path) {
        var target = userPathToFs(path);
        if (fsHas(FS, target)) throw new Error("A file or folder with that name already exists");
        FS.mkdir(target);
        return waitForPersist(mount);
      },
      rename: function (fromPath, toPath) {
        var source = userPathToFs(fromPath);
        var target = userPathToFs(toPath);
        if (source === SD_ROOT) throw new Error("Cannot rename the card root");
        if (fsHas(FS, target)) throw new Error("A file or folder with that name already exists");
        FS.rename(source, target);
        return waitForPersist(mount);
      },
      remove: function (path) {
        var target = userPathToFs(path);
        if (target === SD_ROOT) throw new Error("Cannot delete the card root");
        fsRemoveTree(FS, target);
        return waitForPersist(mount);
      },
      usage: function () {
        var total = { bytes: 0, files: 0, folders: 0 };
        function walk(path) {
          FS.readdir(path).forEach(function (name) {
            if (name === "." || name === "..") return;
            var child = fsJoin(path, name);
            var stat;
            try {
              stat = FS.stat(child);
            } catch (err) {
              return;
            }
            if (FS.isDir(stat.mode)) {
              total.folders += 1;
              walk(child);
            } else {
              total.files += 1;
              total.bytes += stat.size;
            }
          });
        }
        walk(SD_ROOT);
        return total;
      },
      flush: function () {
        return waitForPersist(mount);
      },
    };
  }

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

    function status(text) {
      if (options.onStatus) options.onStatus(text);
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

    function isEditableTarget(target) {
      if (!target || !target.tagName) return false;
      var tag = target.tagName.toUpperCase();
      return tag === "INPUT" || tag === "TEXTAREA" || tag === "SELECT" || target.isContentEditable;
    }

    var KEYS = {
      ArrowDown: SCANCODE.down,
      ArrowUp: SCANCODE.up,
      ArrowLeft: SCANCODE.left,
      ArrowRight: SCANCODE.right,
      Escape: SCANCODE.back,
      Enter: SCANCODE.confirm,
      KeyP: SCANCODE.power,
      KeyH: SCANCODE.home,
    };
    var heldKeys = {};

    function keyHandler(down) {
      return function (e) {
        if (isEditableTarget(e.target)) return;
        var sc = KEYS[e.code] || KEYS[e.key];
        if (!sc || !injectKey) return;
        e.preventDefault();
        if (down) {
          if (e.repeat || heldKeys[e.code]) return;
          heldKeys[e.code] = sc;
          injectKey(sc, 1);
        } else {
          var heldScancode = heldKeys[e.code];
          if (heldScancode) {
            delete heldKeys[e.code];
            injectKey(heldScancode, 0);
          } else {
            injectKey(sc, 0);
          }
        }
      };
    }
    window.addEventListener("keydown", keyHandler(true));
    window.addEventListener("keyup", keyHandler(false));
    window.addEventListener("blur", function () {
      if (!injectKey) return;
      Object.keys(heldKeys).forEach(function (code) {
        injectKey(heldKeys[code], 0);
      });
      heldKeys = {};
    });

    function bindButton(el, scancode) {
      var held = false;
      var press = function (e) {
        if (held || !injectKey) return;
        if (e.type === "pointerdown" && e.button !== undefined && e.button !== 0) return;
        e.preventDefault();
        held = true;
        if (el.setPointerCapture && e.pointerId !== undefined) el.setPointerCapture(e.pointerId);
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
      el.addEventListener("blur", release);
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
            var startFirmware = mod.cwrap("firmware_start", null, []);

            status("Mounting virtual SD card…");
            return initVirtualSd(mod).then(function (sdMount) {
              var files = makeFsApi(mod, sdMount);
              status("Starting firmware…");
              startFirmware();
              sizeCanvas();
              requestAnimationFrame(frame);
              resolve({
                canvas: canvas,
                bindButton: bindButton,
                swipeBack: swipeBack,
                scancodes: SCANCODE,
                fs: files,
              });
            });
          })
          .catch(reject);
      };
      document.head.appendChild(script);
    });
  }

  window.FirmwarePreview = { boot: boot };
})();

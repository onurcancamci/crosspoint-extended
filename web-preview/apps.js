// Import bundled SD-card app builds into the browser preview's virtual SD card.
//
// Reads emulator/apps/apps.json, lists each app and writes the selected .bin
// into /Apps on the IDBFS-backed card so the firmware's Apps screen can see it.
// No dependencies.

(function () {
  function formatBytes(bytes) {
    if (!Number.isFinite(bytes) || bytes <= 0) return "0 B";
    if (bytes < 1024) return bytes + " B";
    var units = ["KB", "MB", "GB"];
    var value = bytes;
    var unit = -1;
    do {
      value /= 1024;
      unit += 1;
    } while (value >= 1024 && unit < units.length - 1);
    var digits = value >= 100 ? 0 : value >= 10 ? 1 : 2;
    return value.toFixed(digits) + " " + units[unit];
  }

  function errorMessage(error) {
    return error && error.message ? error.message : String(error);
  }

  function validApp(app) {
    if (!app || typeof app.file !== "string" || typeof app.name !== "string") return false;
    var file = app.file.trim();
    if (!file || file === "." || file === "..") return false;
    if (/[/\\\0]/.test(file)) return false;
    return app.name.trim().length > 0;
  }

  function mount(device, sdCard) {
    var fs = device.fs;
    var openButton = document.getElementById("sd-import-apps");
    var dialog = document.getElementById("apps-dialog");
    var closeButton = document.getElementById("apps-dialog-close");
    var listEl = document.getElementById("apps-list");
    var messageEl = document.getElementById("apps-message");
    if (!openButton || !dialog || !closeButton || !listEl || !messageEl) return;

    var apps = [];
    var rows = {};
    var loaded = false;
    var loading = null;
    var importingId = null;

    function showMessage(text, isError) {
      messageEl.textContent = text || "";
      messageEl.className = "apps-message" + (isError ? " error" : "");
    }

    function closeDialog() {
      if (dialog.open && dialog.close) dialog.close();
      else dialog.removeAttribute("open");
    }

    function existingAppFiles() {
      var names = {};
      try {
        fs.list("/Apps").forEach(function (entry) {
          if (!entry.isDir) names[entry.name] = true;
        });
      } catch (error) {
        // /Apps does not exist yet.
      }
      return names;
    }

    function refreshStatuses() {
      var existing = existingAppFiles();
      apps.forEach(function (app) {
        var row = rows[app.id || app.file];
        if (!row) return;
        var present = !!existing[app.file];
        row.statusEl.textContent = row.importing ? "Importing…" : present ? "In /Apps" : "Not imported";
        row.statusEl.title = present ? "/Apps/" + app.file : "";
        row.button.textContent = row.importing ? "Importing…" : present ? "Re-import" : "Import";
        row.button.className = present ? "" : "primary";
        row.button.disabled = importingId !== null || !!row.importing;
      });
    }

    function renderApps() {
      listEl.innerHTML = "";
      rows = {};
      if (!apps.length) {
        var empty = document.createElement("li");
        empty.className = "sd-empty";
        empty.textContent = "No bundled apps are available in this preview build.";
        listEl.appendChild(empty);
        return;
      }
      apps.forEach(function (app) {
        var row = document.createElement("li");
        row.className = "app-row";

        var info = document.createElement("div");
        info.className = "app-info";
        var name = document.createElement("span");
        name.className = "app-name";
        name.textContent = app.name;
        info.appendChild(name);
        var file = document.createElement("span");
        file.className = "app-file";
        var details = [app.file, formatBytes(app.size)];
        if (app.required_abi !== undefined) details.push("ABI " + app.required_abi);
        file.textContent = details.join(" · ");
        file.title = "/Apps/" + app.file;
        info.appendChild(file);
        row.appendChild(info);

        var side = document.createElement("div");
        side.className = "app-side";
        var status = document.createElement("span");
        status.className = "app-status";
        side.appendChild(status);
        var button = document.createElement("button");
        button.type = "button";
        button.addEventListener("click", function () {
          importApp(app, rowState);
        });
        side.appendChild(button);
        row.appendChild(side);

        var rowState = { app: app, button: button, statusEl: status, importing: false };
        rows[app.id || app.file] = rowState;
        listEl.appendChild(row);
      });
      refreshStatuses();
    }

    function ensureAppsFolder() {
      var entries = fs.list("/");
      for (var i = 0; i < entries.length; i++) {
        if (entries[i].name === "Apps") {
          if (!entries[i].isDir) throw new Error("/Apps exists but is not a folder");
          return Promise.resolve();
        }
      }
      return Promise.resolve(fs.mkdir("/Apps"));
    }

    function loadApps() {
      if (loaded) {
        renderApps();
        return Promise.resolve();
      }
      if (loading) return loading;
      showMessage("Loading apps…");
      listEl.innerHTML = "";
      loading = fetch("emulator/apps/apps.json", { cache: "no-store" })
        .then(function (response) {
          if (!response.ok) throw new Error("HTTP " + response.status);
          return response.json();
        })
        .then(function (data) {
          if (!data || data.schema !== 1 || !Array.isArray(data.apps)) {
            throw new Error("Invalid app manifest");
          }
          apps = data.apps.filter(validApp).map(function (app) {
            return {
              id: typeof app.id === "string" && app.id ? app.id : app.file,
              name: app.name.trim(),
              file: app.file.trim(),
              size: app.size,
              version: app.version,
              required_abi: app.required_abi,
            };
          });
          loaded = true;
          loading = null;
          renderApps();
          showMessage(apps.length ? "" : "No bundled apps are available in this preview build.");
        })
        .catch(function (error) {
          loading = null;
          showMessage("Could not load the app list: " + errorMessage(error), true);
          throw error;
        });
      return loading;
    }

    function importApp(app, rowState) {
      if (importingId !== null) return;
      importingId = app.id || app.file;
      rowState.importing = true;
      showMessage("Importing " + app.name + "…");
      refreshStatuses();
      fetch("emulator/apps/" + encodeURIComponent(app.file), { cache: "no-store" })
        .then(function (response) {
          if (!response.ok) throw new Error("HTTP " + response.status);
          return response.arrayBuffer();
        })
        .then(function (buffer) {
          return ensureAppsFolder().then(function () {
            return fs.writeFile("/Apps/" + app.file, new Uint8Array(buffer));
          });
        })
        .then(function () {
          rowState.importing = false;
          importingId = null;
          showMessage("Imported " + app.name + " to /Apps/" + app.file);
          refreshStatuses();
          if (sdCard && sdCard.refresh) sdCard.refresh();
        })
        .catch(function (error) {
          rowState.importing = false;
          importingId = null;
          refreshStatuses();
          showMessage("Import failed: " + errorMessage(error), true);
        });
    }

    openButton.addEventListener("click", function () {
      showMessage("");
      if (dialog.showModal) {
        if (!dialog.open) dialog.showModal();
      } else {
        dialog.setAttribute("open", "");
      }
      loadApps().catch(function () {});
    });
    closeButton.addEventListener("click", closeDialog);
    dialog.addEventListener("cancel", function (event) {
      event.preventDefault();
      closeDialog();
    });
  }

  window.AppImportUI = { mount: mount };
})();

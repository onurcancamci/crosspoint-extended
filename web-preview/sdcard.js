// Virtual SD card file manager for the browser preview.
//
// The firmware writes to /fs_ (an IDBFS mount backed by IndexedDB). This file
// renders a small browser-side file browser over the same filesystem: upload,
// download, create folders, rename and delete, plus persistent-storage status.
// No dependencies.

(function () {
  function joinPath(dir, name) {
    return dir === "/" ? "/" + name : dir + "/" + name;
  }

  function parentPath(path) {
    if (!path || path === "/") return "/";
    var index = path.lastIndexOf("/");
    return index <= 0 ? "/" : path.slice(0, index);
  }

  function formatBytes(bytes) {
    if (!Number.isFinite(bytes) || bytes <= 0) return "0 B";
    if (bytes < 1024) return bytes + " B";
    var units = ["KB", "MB", "GB", "TB"];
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

  function makeIcon(isDir) {
    var icon = document.createElement("span");
    icon.className = "sd-icon " + (isDir ? "folder" : "file");
    icon.setAttribute("aria-hidden", "true");
    icon.innerHTML = isDir
      ? '<svg viewBox="0 0 16 16" width="15" height="15"><path fill="currentColor" d="M1.5 3.25A1.25 1.25 0 0 1 2.75 2h3.19c.4 0 .78.16 1.06.44L8.25 3.7h5A1.25 1.25 0 0 1 14.5 4.95v7.8A1.25 1.25 0 0 1 13.25 14h-10.5A1.25 1.25 0 0 1 1.5 12.75v-9.5Z"/></svg>'
      : '<svg viewBox="0 0 16 16" width="15" height="15"><path fill="currentColor" d="M4 1.75h5.19L12.5 5.06v9.19A1.25 1.25 0 0 1 11.25 15.5h-7.5A1.25 1.25 0 0 1 2.5 14.25V3A1.25 1.25 0 0 1 3.75 1.75H4Zm4.75 1.5V5.5h2.25l-2.25-2.25Z"/></svg>';
    return icon;
  }

  function mount(device) {
    var fs = device.fs;
    var currentPath = "/";
    var currentEntries = [];
    var persistState = "checking";
    var quotaBytes = 0;
    var messageTimer = null;

    var statusEl = document.getElementById("sd-status");
    var persistButton = document.getElementById("sd-persist");
    var breadcrumbEl = document.getElementById("sd-breadcrumb");
    var uploadInput = document.getElementById("sd-upload");
    var newFolderButton = document.getElementById("sd-new-folder");
    var refreshButton = document.getElementById("sd-refresh");
    var upButton = document.getElementById("sd-up");
    var messageEl = document.getElementById("sd-message");
    var listEl = document.getElementById("sd-list");

    var dialog = document.getElementById("sd-dialog");
    var form = document.getElementById("sd-dialog-form");
    var dialogTitle = document.getElementById("sd-dialog-title");
    var dialogMessage = document.getElementById("sd-dialog-message");
    var dialogInput = document.getElementById("sd-dialog-input");
    var dialogError = document.getElementById("sd-dialog-error");
    var dialogConfirm = document.getElementById("sd-dialog-confirm");
    var dialogCancel = document.getElementById("sd-dialog-cancel");
    var dialogState = null;

    function showMessage(text, isError) {
      if (messageTimer) {
        clearTimeout(messageTimer);
        messageTimer = null;
      }
      messageEl.textContent = text || "";
      messageEl.className = "sd-message" + (isError ? " error" : "");
      if (text) {
        messageTimer = setTimeout(function () {
          if (messageEl.textContent === text) messageEl.textContent = "";
        }, 5000);
      }
    }

    function showDialogError(message) {
      dialogError.textContent = message || "";
      dialogError.hidden = !message;
    }

    function closeDialog(result) {
      if (dialog.open && dialog.close) dialog.close();
      else dialog.removeAttribute("open");
      var state = dialogState;
      dialogState = null;
      if (state && state.resolve) state.resolve(result);
    }

    function askDialog(options) {
      return new Promise(function (resolve) {
        dialogState = { resolve: resolve, validate: options.validate || null };
        dialogTitle.textContent = options.title || "";
        dialogMessage.textContent = options.message || "";
        dialogMessage.hidden = !options.message;
        dialogInput.hidden = !options.input;
        dialogInput.required = !!options.input;
        dialogInput.value = options.value || "";
        dialogInput.setAttribute("aria-label", options.inputLabel || "Name");
        showDialogError("");
        dialogConfirm.textContent = options.confirmLabel || "OK";
        dialogConfirm.className = options.danger ? "danger" : "primary";
        if (dialog.showModal) dialog.showModal();
        else dialog.setAttribute("open", "");
        if (options.input) {
          setTimeout(function () {
            dialogInput.focus();
            dialogInput.select();
          }, 0);
        }
      });
    }

    dialogCancel.addEventListener("click", function () {
      closeDialog(null);
    });
    dialog.addEventListener("cancel", function (event) {
      event.preventDefault();
      closeDialog(null);
    });
    form.addEventListener("submit", function (event) {
      event.preventDefault();
      if (!dialogState) return;
      var value = dialogInput.hidden ? true : dialogInput.value;
      if (dialogState.validate) {
        var error = dialogState.validate(value);
        if (error) {
          showDialogError(error);
          return;
        }
      }
      closeDialog(value);
    });

    function entryNameError(value, existingNames, ignoreName) {
      var name = String(value || "").trim();
      if (!name) return "Enter a name.";
      if (name === "." || name === "..") return "That name is reserved.";
      if (/[/\\\0]/.test(name)) return "Names cannot contain / or \\.";
      if (name !== ignoreName && existingNames.indexOf(name) !== -1) {
        return "A file or folder with that name already exists.";
      }
      return null;
    }

    function updateStatus() {
      var usage = fs.usage();
      var parts = [
        formatBytes(usage.bytes) + " used",
        usage.files + (usage.files === 1 ? " file" : " files"),
      ];
      if (quotaBytes > 0) parts.push(formatBytes(quotaBytes) + " available");
      if (persistState === "granted") parts.push("persistent");
      else if (persistState === "denied") parts.push("best-effort");
      statusEl.textContent = "Virtual SD card · " + parts.join(" · ");
      persistButton.hidden = persistState !== "denied";
    }

    function refreshStorageInfo() {
      var persisted;
      if (navigator.storage && navigator.storage.persisted) {
        persisted = navigator.storage
          .persisted()
          .then(function (already) {
            if (already) {
              persistState = "granted";
              return;
            }
            if (navigator.storage.persist) {
              return navigator.storage.persist().then(function (granted) {
                persistState = granted ? "granted" : "denied";
              });
            }
            persistState = "unsupported";
          })
          .catch(function () {
            persistState = "unknown";
          });
      } else {
        persistState = "unsupported";
        persisted = Promise.resolve();
      }
      return persisted
        .then(function () {
          if (navigator.storage && navigator.storage.estimate) {
            return navigator.storage
              .estimate()
              .then(function (estimate) {
                quotaBytes = estimate && estimate.quota ? estimate.quota : 0;
              })
              .catch(function () {
                quotaBytes = 0;
              });
          }
        })
        .then(updateStatus);
    }

    function renderBreadcrumb() {
      breadcrumbEl.innerHTML = "";
      var parts = currentPath === "/" ? [] : currentPath.slice(1).split("/");
      var rootButton = document.createElement("button");
      rootButton.type = "button";
      rootButton.textContent = "SD card";
      if (parts.length === 0) {
        rootButton.disabled = true;
        rootButton.setAttribute("aria-current", "page");
      } else {
        rootButton.addEventListener("click", function () {
          navigate("/");
        });
      }
      breadcrumbEl.appendChild(rootButton);
      var accumulated = "";
      parts.forEach(function (part, index) {
        accumulated += "/" + part;
        var separator = document.createElement("span");
        separator.className = "sd-crumb-sep";
        separator.textContent = "/";
        separator.setAttribute("aria-hidden", "true");
        breadcrumbEl.appendChild(separator);
        var button = document.createElement("button");
        button.type = "button";
        button.textContent = part;
        if (index === parts.length - 1) {
          button.disabled = true;
          button.setAttribute("aria-current", "page");
        } else {
          (function (path) {
            button.addEventListener("click", function () {
              navigate(path);
            });
          })(accumulated);
        }
        breadcrumbEl.appendChild(button);
      });
      upButton.disabled = currentPath === "/";
    }

    function renderEntries(entries) {
      listEl.innerHTML = "";
      if (!entries.length) {
        var empty = document.createElement("li");
        empty.className = "sd-empty";
        empty.textContent = "This folder is empty. Upload a book, font or app to get started.";
        listEl.appendChild(empty);
        return;
      }
      entries.forEach(function (entry) {
        var row = document.createElement("li");
        row.className = "sd-row";
        row.dataset.path = entry.path;

        var main = document.createElement("div");
        main.className = "sd-row-main";
        main.appendChild(makeIcon(entry.isDir));

        var name;
        if (entry.isDir) {
          name = document.createElement("button");
          name.type = "button";
          name.className = "sd-name";
          name.title = "Open " + entry.name;
          name.addEventListener("click", function () {
            navigate(entry.path);
          });
        } else {
          name = document.createElement("span");
          name.className = "sd-name";
        }
        var nameText = document.createElement("span");
        nameText.className = "sd-name-text";
        nameText.textContent = entry.name;
        name.appendChild(nameText);
        main.appendChild(name);

        var meta = document.createElement("span");
        meta.className = "sd-meta";
        meta.textContent = entry.isDir ? "Folder" : formatBytes(entry.size);
        main.appendChild(meta);
        row.appendChild(main);

        var actions = document.createElement("div");
        actions.className = "sd-row-actions";
        if (!entry.isDir) {
          var download = document.createElement("button");
          download.type = "button";
          download.textContent = "Download";
          download.setAttribute("aria-label", "Download " + entry.name);
          download.addEventListener("click", function () {
            downloadEntry(entry);
          });
          actions.appendChild(download);
        }
        var rename = document.createElement("button");
        rename.type = "button";
        rename.textContent = "Rename";
        rename.setAttribute("aria-label", "Rename " + entry.name);
        rename.addEventListener("click", function () {
          renameEntry(entry);
        });
        actions.appendChild(rename);

        var remove = document.createElement("button");
        remove.type = "button";
        remove.className = "danger";
        remove.textContent = "Delete";
        remove.setAttribute("aria-label", "Delete " + entry.name);
        remove.addEventListener("click", function () {
          deleteEntry(entry);
        });
        actions.appendChild(remove);

        row.appendChild(actions);
        listEl.appendChild(row);
      });
    }

    function renderAll() {
      var entries;
      try {
        entries = fs.list(currentPath);
      } catch (error) {
        if (currentPath !== "/") {
          currentPath = "/";
          renderAll();
          return;
        }
        showMessage("Could not read the SD card: " + errorMessage(error), true);
        entries = [];
      }
      currentEntries = entries;
      renderBreadcrumb();
      renderEntries(entries);
      updateStatus();
    }

    function navigate(path) {
      currentPath = path || "/";
      showMessage("");
      renderAll();
    }

    function entryNames() {
      return currentEntries.map(function (entry) {
        return entry.name;
      });
    }

    function downloadEntry(entry) {
      try {
        var bytes = fs.readFile(entry.path);
        var blob = new Blob([bytes], { type: "application/octet-stream" });
        var url = URL.createObjectURL(blob);
        var anchor = document.createElement("a");
        anchor.href = url;
        anchor.download = entry.name;
        document.body.appendChild(anchor);
        anchor.click();
        anchor.remove();
        setTimeout(function () {
          URL.revokeObjectURL(url);
        }, 2000);
        showMessage("Downloaded " + entry.name);
      } catch (error) {
        showMessage("Download failed: " + errorMessage(error), true);
      }
    }

    function renameEntry(entry) {
      var names = entryNames().filter(function (name) {
        return name !== entry.name;
      });
      askDialog({
        title: "Rename " + (entry.isDir ? "folder" : "file"),
        message: entry.path,
        input: true,
        inputLabel: "New name",
        value: entry.name,
        confirmLabel: "Rename",
        validate: function (value) {
          return entryNameError(value, names, entry.name);
        },
      }).then(function (value) {
        if (value === null) return;
        var newName = String(value).trim();
        if (newName === entry.name) return;
        var newPath = joinPath(parentPath(entry.path), newName);
        showMessage("Renaming…");
        Promise.resolve()
          .then(function () {
            return fs.rename(entry.path, newPath);
          })
          .then(function () {
            showMessage("Renamed to " + newName);
            renderAll();
          })
          .catch(function (error) {
            showMessage("Rename failed: " + errorMessage(error), true);
            renderAll();
          });
      });
    }

    function deleteEntry(entry) {
      askDialog({
        title: "Delete " + (entry.isDir ? "folder" : "file"),
        message: 'Delete "' + entry.name + '"? This cannot be undone.',
        confirmLabel: "Delete",
        danger: true,
      }).then(function (confirmed) {
        if (!confirmed) return;
        showMessage("Deleting…");
        Promise.resolve()
          .then(function () {
            return fs.remove(entry.path);
          })
          .then(function () {
            showMessage("Deleted " + entry.name);
            renderAll();
          })
          .catch(function (error) {
            showMessage("Delete failed: " + errorMessage(error), true);
            renderAll();
          });
      });
    }

    newFolderButton.addEventListener("click", function () {
      var names = entryNames();
      askDialog({
        title: "New folder",
        message: "Create a folder in " + (currentPath === "/" ? "SD card" : currentPath),
        input: true,
        inputLabel: "Folder name",
        value: "",
        confirmLabel: "Create",
        validate: function (value) {
          return entryNameError(value, names, null);
        },
      }).then(function (value) {
        if (value === null) return;
        var name = String(value).trim();
        showMessage("Creating folder…");
        Promise.resolve()
          .then(function () {
            return fs.mkdir(joinPath(currentPath, name));
          })
          .then(function () {
            showMessage("Created folder " + name);
            renderAll();
          })
          .catch(function (error) {
            showMessage("New folder failed: " + errorMessage(error), true);
            renderAll();
          });
      });
    });

    uploadInput.addEventListener("change", function () {
      var files = Array.prototype.slice.call(uploadInput.files || []);
      uploadInput.value = "";
      if (!files.length) return;
      showMessage("Uploading " + files.length + (files.length === 1 ? " file…" : " files…"));
      var chain = Promise.resolve();
      files.forEach(function (file) {
        chain = chain.then(function () {
          if (!file.name) throw new Error("A selected file has no name");
          return file.arrayBuffer().then(function (buffer) {
            return fs.writeFile(joinPath(currentPath, file.name), new Uint8Array(buffer));
          });
        });
      });
      chain
        .then(function () {
          showMessage("Uploaded " + files.length + (files.length === 1 ? " file" : " files"));
          renderAll();
        })
        .catch(function (error) {
          showMessage("Upload failed: " + errorMessage(error), true);
          renderAll();
        });
    });

    upButton.addEventListener("click", function () {
      if (currentPath !== "/") navigate(parentPath(currentPath));
    });
    refreshButton.addEventListener("click", function () {
      showMessage("Refreshed");
      renderAll();
    });
    persistButton.addEventListener("click", function () {
      if (!navigator.storage || !navigator.storage.persist) return;
      navigator.storage
        .persist()
        .then(function (granted) {
          persistState = granted ? "granted" : "denied";
          updateStatus();
          showMessage(
            granted
              ? "Browser storage is now persistent."
              : "Browser refused persistent storage; files still stay until site data is cleared.",
            !granted,
          );
        })
        .catch(function (error) {
          showMessage("Could not request persistent storage: " + errorMessage(error), true);
        });
    });

    renderAll();
    refreshStorageInfo();

    return {
      refresh: renderAll,
      navigate: navigate,
      currentPath: function () {
        return currentPath;
      },
    };
  }

  window.SdCardUI = { mount: mount };
})();

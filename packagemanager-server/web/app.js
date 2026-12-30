(function () {
  "use strict";

  var state = {
    user: null,
    dbAvailable: true,
    packages: [],
    registryName: "Raha Package Registry",
    ownership: {},
    ownershipLoaded: false,
    status: null
  };

  var $ = function (id) { return document.getElementById(id); };

  function escapeHtml(value) {
    return String(value == null ? "" : value)
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;")
      .replace(/"/g, "&quot;")
      .replace(/'/g, "&#39;");
  }

  function formatBytes(bytes) {
    var n = Number(bytes) || 0;
    if (n < 1024) return n + " B";
    if (n < 1024 * 1024) return (n / 1024).toFixed(1) + " KB";
    return (n / (1024 * 1024)).toFixed(2) + " MB";
  }

  function formatDate(ms) {
    var n = Number(ms);
    if (!n) return "—";
    var d = new Date(n);
    if (isNaN(d.getTime())) return "—";
    return d.toLocaleDateString(undefined, { year: "numeric", month: "short", day: "numeric" });
  }

  function api(method, url, options) {
    options = options || {};
    var headers = options.headers || {};
    var init = { method: method, headers: headers, credentials: "same-origin" };
    if (options.body !== undefined) init.body = options.body;
    return fetch(url, init).then(function (res) {
      var type = res.headers.get("Content-Type") || "";
      if (type.indexOf("application/json") !== -1) {
        return res.json().catch(function () { return {}; }).then(function (data) {
          return { ok: res.ok, status: res.status, data: data };
        });
      }
      return res.text().then(function (text) {
        return { ok: res.ok, status: res.status, data: { error: text } };
      });
    }, function () {
      return { ok: false, status: 0, data: { error: "Network error: could not reach the registry server." } };
    });
  }

  function formBody(values) {
    var parts = [];
    Object.keys(values).forEach(function (key) {
      parts.push(encodeURIComponent(key) + "=" + encodeURIComponent(values[key]));
    });
    return parts.join("&");
  }

  function showResult(el, message, kind) {
    el.textContent = message;
    el.className = "result " + (kind || "");
    el.classList.remove("hidden");
  }

  function clearResult(el) {
    el.classList.add("hidden");
    el.textContent = "";
  }

  function setBanner(message) {
    var el = $("statusBanner");
    if (!message) {
      el.classList.add("hidden");
      el.textContent = "";
      return;
    }
    el.textContent = message;
    el.classList.remove("hidden");
  }

  // --- Data loading ---------------------------------------------------------

  function loadStatus() {
    return api("GET", "/api/v1/status").then(function (res) {
      if (res.ok && res.data) {
        state.status = res.data;
        state.dbAvailable = res.data.mysql_available === true;
        var statusEl = $("serverStatus");
        if (res.data.mysql_available) {
          statusEl.textContent = "MySQL " + (res.data.mysql_server || "connected") + " · database " + (res.data.mysql_database || "");
        } else {
          statusEl.textContent = "MySQL unavailable — publishing, deleting and accounts are disabled";
        }
        if (!res.data.mysql_available) {
          setBanner("The registry server cannot reach its MySQL database. Browsing and downloads still work, but sign-in, registration, publishing and deletion are unavailable." + (res.data.mysql_error ? " (" + res.data.mysql_error + ")" : ""));
        }
      }
    });
  }

  function loadSession() {
    return api("GET", "/api/v1/auth/me").then(function (res) {
      if (res.ok && res.data && res.data.authenticated) {
        state.user = res.data.user;
      } else {
        state.user = null;
      }
      renderAccount();
    });
  }

  function loadPackages() {
    $("packagesLoading").classList.remove("hidden");
    $("packagesError").classList.add("hidden");
    $("packagesEmpty").classList.add("hidden");
    return api("GET", "/api/v1/index.json").then(function (res) {
      $("packagesLoading").classList.add("hidden");
      if (!res.ok || !res.data || !Array.isArray(res.data.packages)) {
        $("packagesError").textContent = "Could not load the package index: " + ((res.data && res.data.error) || "HTTP " + res.status);
        $("packagesError").classList.remove("hidden");
        return;
      }
      state.packages = res.data.packages;
      if (res.data.registry) state.registryName = res.data.registry;
      $("registryTitle").textContent = state.registryName;
      $("brandLink").querySelector("strong").textContent = state.registryName;
      renderPackages();
    });
  }

  function loadOwnership(force) {
    if (state.ownershipLoaded && !force) return Promise.resolve();
    return api("GET", "/api/v1/ownership").then(function (res) {
      state.ownership = {};
      state.ownershipLoaded = true;
      if (res.ok && res.data && Array.isArray(res.data.versions)) {
        res.data.versions.forEach(function (row) {
          state.ownership[row.name + "@" + row.version] = row;
        });
      }
    });
  }

  // --- Grouping -------------------------------------------------------------

  function groupPackages() {
    var groups = {};
    var order = [];
    state.packages.forEach(function (entry) {
      var name = String(entry.name);
      if (!groups[name]) {
        groups[name] = { name: name, versions: [] };
        order.push(name);
      }
      groups[name].versions.push(entry);
    });
    order.forEach(function (name) {
      groups[name].versions.sort(function (a, b) {
        return String(a.version).localeCompare(String(b.version), undefined, { numeric: true, sensitivity: "base" });
      });
      groups[name].latest = groups[name].versions[groups[name].versions.length - 1];
    });
    return order.map(function (name) { return groups[name]; });
  }

  // --- Account rendering ----------------------------------------------------

  function renderAccount() {
    var area = $("accountArea");
    area.innerHTML = "";
    if (state.user) {
      var name = document.createElement("span");
      name.className = "account-name";
      name.textContent = state.user.username;
      var logout = document.createElement("button");
      logout.type = "button";
      logout.className = "btn small";
      logout.textContent = "Sign out";
      logout.addEventListener("click", doLogout);
      area.appendChild(name);
      area.appendChild(logout);
    } else {
      var link = document.createElement("a");
      link.href = "#/account";
      link.textContent = "Sign in / Register";
      area.appendChild(link);
    }
    var notice = $("uploadAuthNotice");
    if (state.user) notice.classList.add("hidden");
    else notice.classList.remove("hidden");
  }

  function doLogout() {
    api("POST", "/api/v1/auth/logout").then(function () {
      state.user = null;
      renderAccount();
      setBanner("");
      renderCurrentView();
    });
  }

  // --- Packages list --------------------------------------------------------

  function sortedFilteredGroups() {
    var query = $("searchInput").value.trim().toLowerCase();
    var sort = $("sortSelect").value;
    var groups = groupPackages();
    if (query) {
      groups = groups.filter(function (group) {
        if (group.name.toLowerCase().indexOf(query) !== -1) return true;
        return group.versions.some(function (v) { return String(v.version).toLowerCase().indexOf(query) !== -1; });
      });
    }
    groups.sort(function (a, b) {
      if (sort === "name-desc") return b.name.localeCompare(a.name);
      if (sort === "versions") return b.versions.length - a.versions.length || a.name.localeCompare(b.name);
      if (sort === "recent") return Number(b.latest.size) - Number(a.latest.size) || a.name.localeCompare(b.name);
      return a.name.localeCompare(b.name);
    });
    // "recent" uses size as a stable tiebreaker; real recency comes from upload order below.
    if (sort === "recent") {
      groups.sort(function (a, b) {
        return String(b.latest.version).localeCompare(String(a.latest.version), undefined, { numeric: true }) || a.name.localeCompare(b.name);
      });
    }
    return groups;
  }

  function renderPackages() {
    var grid = $("packageGrid");
    var groups = sortedFilteredGroups();
    grid.innerHTML = "";
    if (groups.length === 0) {
      $("packagesEmpty").classList.remove("hidden");
      return;
    }
    $("packagesEmpty").classList.add("hidden");
    groups.forEach(function (group) {
      var latest = group.latest;
      var card = document.createElement("article");
      card.className = "package-card";

      var top = document.createElement("div");
      top.className = "card-top";
      var title = document.createElement("h2");
      var link = document.createElement("a");
      link.href = "#/package/" + encodeURIComponent(group.name);
      link.textContent = group.name;
      title.appendChild(link);
      top.appendChild(title);
      var badge = document.createElement("span");
      badge.className = "version-badge";
      badge.textContent = "v" + latest.version;
      top.appendChild(badge);
      card.appendChild(top);

      var meta = document.createElement("div");
      meta.className = "card-meta";
      meta.innerHTML =
        "<span>" + group.versions.length + " version" + (group.versions.length === 1 ? "" : "s") + "</span>" +
        "<span>·</span><span>Latest " + escapeHtml(formatBytes(latest.size)) + "</span>" +
        (latest.has_risk_data || latest.has_risk_model ? "<span>·</span><span class=\"badge risk\">Risk data</span>" : "");
      card.appendChild(meta);

      var actions = document.createElement("div");
      actions.className = "card-actions";
      var view = document.createElement("a");
      view.className = "btn small";
      view.href = "#/package/" + encodeURIComponent(group.name);
      view.textContent = "Details";
      actions.appendChild(view);
      var download = document.createElement("a");
      download.className = "btn small primary";
      download.href = "/" + latest.rpkg;
      download.setAttribute("download", "");
      download.textContent = "Download .rpkg";
      actions.appendChild(download);
      card.appendChild(actions);

      grid.appendChild(card);
    });
  }

  // --- Package detail -------------------------------------------------------

  function renderPackageDetail(name) {
    var host = $("packageDetail");
    host.innerHTML = "";
    var group = groupPackages().filter(function (g) { return g.name === name; })[0];
    if (!group) {
      host.innerHTML = "<div class=\"state error\">Package <strong>" + escapeHtml(name) + "</strong> was not found in the registry. <a href=\"#/\">Back to packages</a></div>";
      return;
    }
    loadOwnership().then(function () {
      var versionsDesc = group.versions.slice().reverse();
      var latest = group.latest;
      var head = document.createElement("div");
      head.className = "panel detail-head";
      head.innerHTML =
        "<div>" +
          "<h1>" + escapeHtml(group.name) + "</h1>" +
          "<div class=\"detail-sub\">" +
            "<span class=\"version-badge\">Latest v" + escapeHtml(latest.version) + "</span>" +
            "<span class=\"muted\">" + group.versions.length + " published version" + (group.versions.length === 1 ? "" : "s") + "</span>" +
            (latest.has_risk_data || latest.has_risk_model ? "<span class=\"badge risk\">Includes risk data</span>" : "") +
          "</div>" +
        "</div>" +
        "<a class=\"btn primary\" href=\"/" + escapeHtml(latest.rpkg) + "\" download>Download latest .rpkg</a>";
      host.appendChild(head);

      var install = document.createElement("div");
      install.className = "panel";
      install.innerHTML =
        "<h2>Install with Raha</h2>" +
        "<p class=\"muted small\">Point the package manager at this registry, then add <code>" + escapeHtml(group.name) + "</code>. The package archive is a static file, so it can also be downloaded directly or mirrored.</p>" +
        "<p><code>raha add " + escapeHtml(group.name) + " --registry " + escapeHtml(window.location.origin) + "</code></p>";
      host.appendChild(install);

      var tablePanel = document.createElement("div");
      tablePanel.className = "panel";
      tablePanel.innerHTML = "<h2>Versions</h2>";

      var wrap = document.createElement("div");
      wrap.className = "table-wrap";
      var table = document.createElement("table");
      table.innerHTML =
        "<thead><tr>" +
          "<th>Version</th><th>Size</th><th>SHA-256</th><th>Risk data</th><th>Publisher</th><th>Actions</th>" +
        "</tr></thead>";
      var tbody = document.createElement("tbody");
      versionsDesc.forEach(function (entry) {
        var tr = document.createElement("tr");
        var owner = state.ownership[entry.name + "@" + entry.version];
        var isOwner = state.user && owner && Number(owner.owner_user_id) === Number(state.user.id);
        var risk = [];
        if (entry.has_risk_data) risk.push("data");
        if (entry.has_risk_model) risk.push("model");

        tr.innerHTML =
          "<td><strong>" + escapeHtml(entry.version) + "</strong></td>" +
          "<td>" + escapeHtml(formatBytes(entry.size)) + "</td>" +
          "<td class=\"mono\">" + escapeHtml(entry.sha256) + "</td>" +
          "<td>" + (risk.length ? "<span class=\"badge risk\">" + escapeHtml(risk.join(" + ")) + "</span>" : "<span class=\"muted\">—</span>") + "</td>" +
          "<td>" + (owner ? "<span class=\"badge owner\">" + escapeHtml(owner.owner_username) + "</span>" : "<span class=\"muted\">—</span>") + "</td>";

        var cell = document.createElement("td");
        cell.className = "actions-cell";
        var dl = document.createElement("a");
        dl.className = "btn small primary";
        dl.href = "/" + entry.rpkg;
        dl.setAttribute("download", "");
        dl.textContent = "Download";
        cell.appendChild(dl);

        if (isOwner) {
          var del = document.createElement("button");
          del.type = "button";
          del.className = "btn small danger";
          del.textContent = "Delete";
          del.addEventListener("click", function () {
            if (!window.confirm("Delete " + entry.name + " version " + entry.version + "? This removes the archive and index entry from the registry.")) return;
            del.disabled = true;
            del.textContent = "Deleting…";
            api("DELETE", "/api/v1/packages/" + encodeURIComponent(entry.name) + "/" + encodeURIComponent(entry.version)).then(function (res) {
              if (res.ok) {
                setBanner("");
                loadOwnership(true).then(function () {
                  loadPackages().then(function () {
                    renderPackageDetail(name);
                    renderUploadState();
                  });
                });
              } else {
                del.disabled = false;
                del.textContent = "Delete";
                setBanner("Delete failed: " + ((res.data && res.data.error) || "HTTP " + res.status));
              }
            });
          });
          cell.appendChild(del);
        }
        tr.appendChild(cell);
        tbody.appendChild(tr);
      });
      table.appendChild(tbody);
      wrap.appendChild(table);
      tablePanel.appendChild(wrap);
      host.appendChild(tablePanel);
    });
  }

  // --- Upload ---------------------------------------------------------------

  function renderUploadState() {
    var form = $("uploadForm");
    var button = $("uploadButton");
    var notice = $("uploadAuthNotice");
    if (state.user && state.dbAvailable) {
      notice.classList.add("hidden");
      button.disabled = false;
    } else if (!state.dbAvailable) {
      notice.classList.remove("hidden");
      notice.innerHTML = "<span>Publishing is unavailable while MySQL is unreachable.</span>";
      button.disabled = true;
    } else {
      notice.classList.remove("hidden");
      notice.innerHTML = "<span>You need an account to publish or delete packages.</span><a href=\"#/account\" class=\"btn small\">Sign in or register</a>";
      button.disabled = true;
    }
    if (!form.dataset.bound) {
      form.dataset.bound = "1";
      $("uploadFile").addEventListener("change", function () {
        var file = $("uploadFile").files[0];
        var info = $("uploadSelection");
        if (!file) {
          info.classList.add("hidden");
          return;
        }
        info.textContent = file.name + " · " + formatBytes(file.size);
        info.classList.remove("hidden");
      });
      form.addEventListener("submit", handleUpload);
    }
  }

  function handleUpload(event) {
    event.preventDefault();
    var file = $("uploadFile").files[0];
    var result = $("uploadResult");
    clearResult(result);
    if (!state.user) {
      setBanner("Sign in before publishing a package.");
      window.location.hash = "#/account";
      return;
    }
    if (!file) {
      showResult(result, "Choose a .rpkg package archive first.", "error");
      return;
    }
    var maxBytes = state.status && state.status.max_upload_bytes ? Number(state.status.max_upload_bytes) : 0;
    if (maxBytes && file.size > maxBytes) {
      showResult(result, "This package is " + formatBytes(file.size) + ", which exceeds the server upload limit of " + formatBytes(maxBytes) + ".", "error");
      return;
    }
    var button = $("uploadButton");
    var progress = $("uploadProgress");
    var bar = $("uploadProgressBar");
    button.disabled = true;
    button.textContent = "Publishing…";
    progress.classList.remove("hidden");
    bar.style.width = "0%";

    var xhr = new XMLHttpRequest();
    xhr.open("POST", "/api/v1/packages");
    xhr.setRequestHeader("Content-Type", "application/octet-stream");
    xhr.withCredentials = true;
    xhr.upload.onprogress = function (e) {
      if (e.lengthComputable) {
        bar.style.width = Math.round((e.loaded / e.total) * 100) + "%";
      }
    };
    xhr.onload = function () {
      button.disabled = false;
      button.textContent = "Publish package";
      progress.classList.add("hidden");
      var data = {};
      try { data = JSON.parse(xhr.responseText || "{}"); } catch (err) { data = { error: xhr.responseText }; }
      if (xhr.status >= 200 && xhr.status < 300 && data.ok) {
        showResult(result, "Published " + data.package.name + " version " + data.package.version + ".", "success");
        $("uploadForm").reset();
        $("uploadSelection").classList.add("hidden");
        state.ownershipLoaded = false;
        loadPackages().then(function () {
          window.location.hash = "#/package/" + encodeURIComponent(data.package.name);
        });
      } else {
        showResult(result, (data && data.error) || ("Upload failed with HTTP " + xhr.status), "error");
      }
    };
    xhr.onerror = function () {
      button.disabled = false;
      button.textContent = "Publish package";
      progress.classList.add("hidden");
      showResult(result, "Network error while uploading the package.", "error");
    };
    xhr.send(file);
  }

  // --- Auth forms -----------------------------------------------------------

  function bindAuthForms() {
    $("loginForm").addEventListener("submit", function (event) {
      event.preventDefault();
      var result = $("loginResult");
      clearResult(result);
      api("POST", "/api/v1/auth/login", {
        headers: { "Content-Type": "application/x-www-form-urlencoded" },
        body: formBody({ username: $("loginUsername").value, password: $("loginPassword").value })
      }).then(function (res) {
        if (res.ok && res.data && res.data.ok) {
          state.user = res.data.user;
          renderAccount();
          renderUploadState();
          setBanner("");
          $("loginForm").reset();
          window.location.hash = "#/upload";
        } else {
          showResult(result, (res.data && res.data.error) || "Sign in failed.", "error");
        }
      });
    });

    $("registerForm").addEventListener("submit", function (event) {
      event.preventDefault();
      var result = $("registerResult");
      clearResult(result);
      var username = $("registerUsername").value;
      var password = $("registerPassword").value;
      var confirm = $("registerConfirm").value;
      if (password !== confirm) {
        showResult(result, "Passwords do not match.", "error");
        return;
      }
      api("POST", "/api/v1/auth/register", {
        headers: { "Content-Type": "application/x-www-form-urlencoded" },
        body: formBody({ username: username, password: password })
      }).then(function (res) {
        if (res.ok && res.data && res.data.ok) {
          state.user = res.data.user;
          renderAccount();
          renderUploadState();
          setBanner("");
          $("registerForm").reset();
          window.location.hash = "#/upload";
        } else {
          showResult(result, (res.data && res.data.error) || "Registration failed.", "error");
        }
      });
    });
  }

  // --- Router ---------------------------------------------------------------

  var currentView = "packages";

  function showView(viewName) {
    currentView = viewName;
    ["packages", "package", "upload", "account"].forEach(function (name) {
      $("view-" + name).classList.toggle("hidden", name !== viewName);
    });
    document.querySelectorAll("[data-nav]").forEach(function (link) {
      link.classList.toggle("active", link.getAttribute("data-nav") === viewName);
    });
  }

  function renderCurrentView() {
    if (currentView === "packages") {
      renderPackages();
    } else if (currentView === "upload") {
      renderUploadState();
    } else if (currentView === "package") {
      var match = window.location.hash.match(/^#\/package\/(.+)$/);
      if (match) renderPackageDetail(decodeURIComponent(match[1]));
    }
  }

  function route() {
    var hash = window.location.hash || "#/";
    if (hash.indexOf("#/package/") === 0) {
      showView("package");
      var name = decodeURIComponent(hash.slice("#/package/".length));
      if (!name) {
        window.location.hash = "#/";
        return;
      }
      renderPackageDetail(name);
    } else if (hash === "#/upload") {
      showView("upload");
      renderUploadState();
    } else if (hash === "#/account") {
      showView("account");
    } else {
      showView("packages");
      renderPackages();
    }
    window.scrollTo(0, 0);
  }

  // --- Init -----------------------------------------------------------------

  function init() {
    bindAuthForms();
    $("searchInput").addEventListener("input", renderPackages);
    $("sortSelect").addEventListener("change", renderPackages);
    renderUploadState();
    window.addEventListener("hashchange", route);
    Promise.all([loadStatus(), loadSession()]).then(function () {
      return loadPackages();
    }).then(function () {
      return loadOwnership(true);
    }).then(function () {
      route();
    });
  }

  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", init);
  } else {
    init();
  }
})();

(function () {
  "use strict";

  var downloads = {
    windows: {
      label: "Windows",
      href: "downloads/RahaLang-windows-installer.exe",
      button: "Download for Windows",
      title: "Recommended for Windows",
      message: "Download the Windows installer to get Raha Lang and the raha and rh commands."
    },
    linux: {
      label: "Linux",
      href: "downloads/RahaLang-linux.tar.gz",
      button: "Download for Linux",
      title: "Recommended for Linux",
      message: "Download the Linux archive to get Raha Lang and the raha and rh commands."
    }
  };

  function detectOperatingSystem() {
    var platform = "";
    if (navigator.userAgentData && navigator.userAgentData.platform) {
      platform = navigator.userAgentData.platform;
    } else if (navigator.platform) {
      platform = navigator.platform;
    }
    var source = (platform + " " + (navigator.userAgent || "")).toLowerCase();
    if (source.indexOf("windows") !== -1 || source.indexOf("win32") !== -1 || source.indexOf("win64") !== -1) {
      return "windows";
    }
    if (source.indexOf("android") !== -1) return "unknown";
    if (source.indexOf("linux") !== -1 || source.indexOf("x11") !== -1) {
      return "linux";
    }
    return "unknown";
  }

  function applyRecommendation(os) {
    var badge = document.getElementById("osBadge");
    var title = document.getElementById("osTitle");
    var message = document.getElementById("osMessage");
    var primary = document.getElementById("primaryDownload");
    var cards = document.querySelectorAll(".download-card");

    for (var i = 0; i < cards.length; i++) {
      var card = cards[i];
      var cardOs = card.getAttribute("data-os");
      var pill = card.querySelector(".pill");
      card.classList.toggle("recommended", cardOs === os);
      if (pill) {
        var label = pill.getAttribute("data-os-label") || "";
        pill.textContent = cardOs === os ? label + " · Recommended" : label;
      }
    }

    if (!downloads[os]) {
      badge.textContent = "Operating system not detected";
      title.textContent = "Choose your download";
      message.textContent = "We could not detect your operating system automatically. Pick the package that matches your system below.";
      primary.textContent = "See all downloads";
      primary.href = "#all-downloads";
      primary.removeAttribute("download");
      return;
    }

    var choice = downloads[os];
    badge.textContent = "Detected: " + choice.label;
    title.textContent = choice.title;
    message.textContent = choice.message;
    primary.textContent = choice.button;
    primary.href = choice.href;
    primary.setAttribute("download", "");
  }

  applyRecommendation(detectOperatingSystem());
})();

import pathlib

root = pathlib.Path(r"C:\Users\Administrator\Documents\Codex\2026-11-28\hi\outputs\fx_svm_boot")
b64_lines = [
    line.split("=", 1)[-1] if not line.startswith("data:") else line
    for line in (root / "build" / "wall_b64.txt").read_text(encoding="utf-8").strip().splitlines()
]
b64_map = {
    "7jmooo": b64_lines[0],
    "yqwmod": b64_lines[1],
    "mlrdwk": b64_lines[2],
}

html_template = """<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8" />
<meta name="viewport" content="width=device-width, initial-scale=1.0" />
<title>Boot Menu</title>
<style>
  * {
    box-sizing: border-box;
    margin: 0;
    padding: 0;
    user-select: none;
  }

  html, body {
    width: 100%;
    height: 100%;
    background: #000000;
    color: #ffffff;
    font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", "Inter", sans-serif;
    overflow: hidden;
  }

  .screen {
    position: relative;
    width: 100%;
    height: 520px;
    background: #000000;
    display: flex;
    align-items: center;
    justify-content: center;
    overflow: hidden;
    outline: none;
  }

  @media (min-height: 600px) {
    .screen {
      height: 100vh;
    }
  }

  .bg {
    position: absolute;
    inset: 0;
    background-size: cover;
    background-position: center;
    background-repeat: no-repeat;
    filter: brightness(0.82);
    transition: background-image 0.2s ease;
  }

  .vignette {
    position: absolute;
    inset: 0;
    background: radial-gradient(circle at center, rgba(0,0,0,0.2) 0%, rgba(0,0,0,0.85) 100%);
    pointer-events: none;
  }

  .os-row {
    position: relative;
    z-index: 2;
    display: flex;
    align-items: center;
    justify-content: center;
    gap: 56px;
  }

  .os-item {
    display: flex;
    flex-direction: column;
    align-items: center;
    justify-content: center;
    gap: 18px;
    width: 164px;
    height: 164px;
    border-radius: 14px;
    background: rgba(0, 0, 0, 0.65);
    border: 1px solid rgba(255, 255, 255, 0.14);
    cursor: pointer;
    transition: all 0.14s ease;
  }

  .os-item svg {
    width: 54px;
    height: 54px;
    fill: #666666;
    transition: fill 0.14s ease, transform 0.14s ease;
  }

  .os-name {
    font-size: 14px;
    font-weight: 500;
    letter-spacing: 0.04em;
    color: #666666;
    transition: color 0.14s ease;
  }

  .os-item:hover,
  .os-item.active {
    background: rgba(16, 16, 16, 0.92);
    border-color: #ffffff;
  }

  .os-item:hover svg,
  .os-item.active svg {
    fill: #ffffff;
    transform: scale(1.04);
  }

  .os-item:hover .os-name,
  .os-item.active .os-name {
    color: #ffffff;
  }
</style>
</head>
<body>
  <div class="screen" tabindex="0" id="screen">
    <div class="bg" id="bg"></div>
    <div class="vignette"></div>

    <div class="os-row">
      <div class="os-item active" id="os-0" onclick="selectOs(0)">
        <svg viewBox="0 0 88 88" xmlns="http://www.w3.org/2000/svg">
          <path d="M0 12.402l35.687-4.86.016 34.423-35.67.203zm35.67 33.529l.028 34.453L.028 75.48.026 45.7zm4.326-39.025L87.314 0v41.527l-47.318.376zm47.329 39.349l-.011 41.34-47.318-6.678-.066-34.739z"/>
        </svg>
        <div class="os-name">Windows</div>
      </div>

      <div class="os-item" id="os-1" onclick="selectOs(1)">
        <svg viewBox="0 0 256 256" xmlns="http://www.w3.org/2000/svg">
          <path d="M127.992 0C116.613 27.855 109.72 46.065 97.105 73.11c7.742 8.215 17.258 17.78 32.658 28.613-16.572-6.82-27.882-13.666-36.322-20.77C77.31 114.614 52.008 162.772 0 256c40.387-23.33 71.755-37.717 100.903-43.208-1.252-5.385-1.962-11.21-1.912-17.298l.048-1.31c.642-25.875 14.11-45.747 30.043-44.397 15.933 1.35 28.318 23.408 27.675 49.283-.12 4.872-.672 9.55-1.602 13.938 28.832 5.643 59.897 19.98 99.845 43.092-7.878-14.487-14.918-27.547-21.613-39.96-10.57-8.192-21.588-18.855-44.063-30.378 15.447 4.015 26.51 8.647 35.145 13.837C156.453 72.81 151.01 56.518 127.992 0z"/>
        </svg>
        <div class="os-name">Arch Linux</div>
      </div>
    </div>
  </div>

  <script>
    const wallpapers = [
      "__W1__",
      "__W2__",
      "__W3__"
    ];

    let currentOs = 0;
    let currentBg = Math.floor(Math.random() * wallpapers.length);

    function applyBg(idx) {
      currentBg = idx % wallpapers.length;
      document.getElementById("bg").style.backgroundImage = "url('" + wallpapers[currentBg] + "')";
    }

    function selectOs(idx) {
      currentOs = idx;
      document.getElementById("os-0").classList.toggle("active", idx === 0);
      document.getElementById("os-1").classList.toggle("active", idx === 1);
    }

    window.addEventListener("keydown", (e) => {
      if (e.key === "ArrowRight" || e.key === "ArrowLeft" || e.key === "Tab") {
        e.preventDefault();
        selectOs(currentOs === 0 ? 1 : 0);
      }
    });

    document.getElementById("bg").addEventListener("click", () => {
      applyBg((currentBg + 1) % wallpapers.length);
    });

    applyBg(currentBg);
  </script>
</body>
</html>
"""

artifact_html = (
    html_template
    .replace("__W1__", b64_map["7jmooo"])
    .replace("__W2__", b64_map["yqwmod"])
    .replace("__W3__", b64_map["mlrdwk"])
)

local_html = (
    html_template
    .replace("__W1__", "wallpapers/7jmooo.png")
    .replace("__W2__", "wallpapers/yqwmod.jpg")
    .replace("__W3__", "wallpapers/mlrdwk.jpg")
)

(root / "theme_preview.html").write_text(local_html, encoding="utf-8")
artifact_path = pathlib.Path(r"C:\Users\Administrator\.gemini\antigravity\brain\6d277fc9-5768-4f95-8f1d-2d9510d241ef\uefi_theme_preview.html")
artifact_path.write_text(artifact_html, encoding="utf-8")
print("OK", artifact_path.stat().st_size)

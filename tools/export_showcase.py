"""Package privacy-reviewed application captures and original brand artwork."""
from pathlib import Path
import sys

from PIL import Image, ImageDraw, ImageFont, ImageOps


ROOT = Path(__file__).resolve().parents[1]
SHOW = ROOT / "docs" / "showcase"
BRAND = ROOT / "resources" / "branding"


def thumbnail(path, output, width=1300):
    image = Image.open(path).convert("RGB")
    image.thumbnail((width, width), Image.Resampling.LANCZOS)
    image.save(output, "WEBP", quality=86, method=6)


def font(size, bold=False):
    filenames = ["segoeuib.ttf" if bold else "segoeui.ttf", "DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf"]
    for name in filenames:
        for candidate in (name, str(Path("C:/Windows/Fonts") / name)):
            try:
                return ImageFont.truetype(candidate, size)
            except OSError:
                pass
    return ImageFont.load_default(size=size)


def hero(dashboard, size, output):
    width, height = size
    canvas = ImageOps.fit(Image.open(ROOT / "resources/artwork/dashboard_landscape.jpg"), size)
    overlay = Image.new("RGBA", size)
    fade = ImageDraw.Draw(overlay)
    for x in range(width):
        fade.line((x, 0, x, height), fill=(10, 17, 23, 230 - int(x / width * 85)))
    canvas = Image.alpha_composite(canvas.convert("RGBA"), overlay)
    draw = ImageDraw.Draw(canvas)
    padding = int(width * .056)
    icon_size = int(height * .133)
    icon = Image.open(BRAND / "icon_master.png").resize((icon_size, icon_size), Image.Resampling.LANCZOS)
    canvas.alpha_composite(icon, (padding, int(height * .17)))
    draw.text((padding, int(height * .33)), "Endstone\nManager", font=font(int(width * .053), True),
              fill="#F1F5F9", spacing=0)
    draw.text((padding, int(height * .63)), "Your server. Your world.", font=font(int(width * .020)), fill="#D2DFEA")
    draw.text((padding, int(height * .69)), "Your control.", font=font(int(width * .023), True), fill="#55E87A")
    draw.line((padding, int(height * .79), int(width * .32), int(height * .79)), fill="#55E87A", width=2)
    screenshot = Image.open(dashboard).convert("RGBA")
    screenshot.thumbnail((int(width * .60), int(height * .79)), Image.Resampling.LANCZOS)
    left = width - padding // 2 - screenshot.width
    top = (height - screenshot.height) // 2
    draw.rounded_rectangle((left - 11, top - 11, left + screenshot.width + 11, top + screenshot.height + 11),
                           radius=14, fill="#0e171d", outline="#55e87a", width=2)
    canvas.alpha_composite(screenshot, (left, top))
    canvas.convert("RGB").save(output, quality=89)


def main():
    captures = Path(sys.argv[1])
    dashboard = captures / "release-dashboard-real.png"
    if not dashboard.is_file():
        raise SystemExit("Run the real Endstone dashboard capture before preparing the showcase.")
    shots = SHOW / "screenshots"
    shots.mkdir(parents=True, exist_ok=True)
    entries = {
        "dashboard": dashboard.name, "console": "phase7-console.png", "servers": "phase7-servers.png",
        "quick-setup": "createServer.png", "players": "phase7-players.png", "plugins": "phase7-plugins.png",
        "addons": "phase7-addons.png", "performance": "phase7-performance.png",
        "configuration": "phase7-configuration.png", "worlds": "phase7-worlds.png",
        "files": "phase7-files.png", "backups": "phase8-backups.png", "backup": "release-backup-038.png",
        "scheduler": "phase8-scheduler.png", "diagnostics": "phase9-diagnostics-themed.png",
        "audio": "phase9-audio-settings.png", "effects": "phase9-effects-balanced.png",
        "light": "dashboard-light.png", "compact": "phase7-compact-sidebar.png",
    }
    for name, candidate in entries.items():
        source = captures / candidate
        if source.is_file():
            thumbnail(source, shots / f"{name}.webp")
        else:
            print(f"Capture missing: {candidate}")
    for name, pattern, duration in [
        ("live-database-backup", "release-backup-*.png", 950),
        ("workspace-navigation", "release-nav-*.png", 110),
    ]:
        frames = []
        for path in sorted(captures.glob(pattern)):
            image = Image.open(path).convert("RGB")
            image.thumbnail((760, 480), Image.Resampling.LANCZOS)
            frames.append(image.quantize(colors=96))
        if frames:
            frames[0].save(SHOW / f"{name}.gif", append_images=frames[1:], save_all=True,
                           duration=duration, optimize=True, loop=0)
    Image.open(BRAND / "icon_256.png").save(SHOW / "brand-icon.webp", quality=94, method=6)
    hero(dashboard, (1600, 760), SHOW / "hero.webp")
    hero(dashboard, (1280, 640), SHOW / "social-preview.png")


if __name__ == "__main__":
    main()

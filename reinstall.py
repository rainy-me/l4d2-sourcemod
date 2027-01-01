import re
import shutil
import subprocess
import winreg
from collections.abc import Iterator
from pathlib import Path

REPO = Path(__file__).parent
PLUGIN_DIRS = [
    REPO / "plugins" / d for d in ("libs", "public", "rainy")
]  # plugins/archive는 설치 안 함
STEAM_KEYS = (
    (winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam"),
    (winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\WOW6432Node\Valve\Steam"),
)


def is_l4d2_dir(path: Path) -> bool:
    return (path / "left4dead2.exe").exists()


def steam_libraries() -> Iterator[Path]:
    """Steam 레지스트리 + libraryfolders.vdf 에서 라이브러리 폴더 목록 수집."""
    for hive, key in STEAM_KEYS:
        try:
            with winreg.OpenKey(hive, key) as k:
                root = Path(winreg.QueryValueEx(k, "InstallPath")[0])
        except OSError:
            continue
        yield root
        vdf = root / "steamapps/libraryfolders.vdf"
        if vdf.exists():
            for p in re.findall(r'"path"\s*"([^"]+)"', vdf.read_text(encoding="utf-8")):
                yield Path(p.replace("\\\\", "\\"))


def find_l4d2_dir() -> Path | None:
    for lib in dict.fromkeys(steam_libraries()):
        game = lib / "steamapps/common/Left 4 Dead 2"
        if is_l4d2_dir(game):
            return game
    return None


def ask_l4d2_dir() -> Path:
    print("Left 4 Dead 2 설치 폴더를 자동으로 찾지 못했습니다.")
    while True:
        raw = input("left4dead2.exe가 있는 폴더 경로 (Enter 시 취소): ").strip('" ')
        if not raw:
            raise SystemExit(1)
        path = Path(raw)
        if is_l4d2_dir(path):
            return path
        print("  그 폴더에 left4dead2.exe가 없습니다.")


def uninstall(game_dir: Path) -> None:
    """addons 폴더 내 모든 항목 삭제 (workshop, readme.txt 제외) 및 cfg/sourcemod 삭제."""
    for item in (game_dir / "addons").iterdir():
        if item.name in ("workshop", "readme.txt"):
            continue
        if item.is_dir():
            shutil.rmtree(item)
        else:
            item.unlink()
    cfg_dir = game_dir / "cfg/sourcemod"
    if cfg_dir.exists():
        shutil.rmtree(cfg_dir)
    print("삭제 완료.")


def install(game_dir: Path) -> None:
    for src, dst in (
        (REPO / "base", game_dir),
        *((d, game_dir / "addons/sourcemod") for d in PLUGIN_DIRS),
        (REPO / "plugins_metamod", game_dir),
    ):
        for item in sorted(
            i for i in src.iterdir() if i.is_dir() and not i.name.endswith("-linux")
        ):
            shutil.copytree(item, dst, dirs_exist_ok=True)
    print("설치 완료.")


def disable_nextmap(game_dir: Path) -> None:
    """설치된 nextmap.smx를 plugins/disabled 폴더로 옮겨 비활성화."""
    plugins = game_dir / "addons/sourcemod/plugins"
    smx = plugins / "nextmap.smx"
    if not smx.exists():
        raise SystemExit("오류: plugins 폴더에 nextmap.smx가 없습니다.")
    smx.replace(plugins / "disabled/nextmap.smx")
    print("nextmap.smx 비활성화 완료.")


def disable_flood_check(game_dir: Path) -> None:
    """설치된 sourcemod.cfg의 sm_flood_time을 0으로 바꿔 채팅 도배 방지를 끈다."""
    cfg = game_dir / "cfg/sourcemod/sourcemod.cfg"
    # 줄바꿈(CRLF)을 그대로 두려고 바이트로 읽고 쓴다
    data, count = re.subn(
        rb"(?m)^sm_flood_time[^\r\n]*", b"sm_flood_time 0", cfg.read_bytes()
    )
    if count == 0:
        raise SystemExit("오류: sourcemod.cfg에 sm_flood_time이 없습니다.")
    cfg.write_bytes(data)
    print("채팅 도배 방지 해제 완료.")


def compile_plugins(game_dir: Path) -> None:
    """리포지토리의 PLUGIN_DIRS에 있는 .sp 파일을 컴파일해 plugins 폴더로 이동."""
    scripting_dir = game_dir / "addons/sourcemod/scripting"
    for sp in sorted(i.name for d in PLUGIN_DIRS for i in d.glob("*/scripting/*.sp")):
        # flush해야 spcomp 출력보다 먼저 찍힌다
        print(f"\n컴파일: {sp}", flush=True)
        result = subprocess.run(
            [
                scripting_dir / "spcomp.exe",
                sp,
                "-iinclude",
                f"-o../plugins/{Path(sp).stem}.smx",
            ],
            cwd=scripting_dir,
            check=False,
        )
        if result.returncode != 0:
            raise SystemExit(f"\n오류: {sp} 컴파일 실패")
    print("컴파일 및 적용 완료.")


def main() -> None:
    l4d2_dir = find_l4d2_dir() or ask_l4d2_dir()
    print(f"게임 경로: {l4d2_dir}")
    game_dir = l4d2_dir / "left4dead2"
    uninstall(game_dir)
    install(game_dir)
    disable_nextmap(game_dir)
    disable_flood_check(game_dir)
    compile_plugins(game_dir)


if __name__ == "__main__":
    main()

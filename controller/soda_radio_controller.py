import asyncio
import configparser
import json
import logging
import os
import subprocess
import sys
import time
from pathlib import Path

import psutil
from comtypes import CoInitialize, CoUninitialize
from pycaw.pycaw import AudioUtilities, ISimpleAudioVolume
from winrt.windows.media.control import (
    GlobalSystemMediaTransportControlsSessionManager as SessionManager,
)

BASE_DIR = Path(__file__).resolve().parent
CONFIG_PATH = BASE_DIR / "config.ini"
if not CONFIG_PATH.exists() and (BASE_DIR.parent / "config.ini").exists():
    CONFIG_PATH = BASE_DIR.parent / "config.ini"

LOG_PATH = BASE_DIR / "controller.log"
NOW_PLAYING_PATH = BASE_DIR / "now_playing.txt"


def load_config() -> dict:
    cfg = configparser.ConfigParser(interpolation=None)
    if CONFIG_PATH.exists():
        cfg.read(CONFIG_PATH, encoding="utf-8")

    def get_csv(section: str, key: str, default: str) -> tuple[str, ...]:
        raw = cfg.get(section, key, fallback=default)
        return tuple(x.strip().lower() for x in raw.split(",") if x.strip())

    launcher_raw = cfg.get(
        "player",
        "launcher_path",
        fallback=r"%LOCALAPPDATA%\Programs\Soda Music\SodaMusicLauncher.exe",
    ).strip()

    return {
        "udp_host": cfg.get("general", "udp_host", fallback="127.0.0.1").strip(),
        "udp_port": cfg.getint("general", "udp_port", fallback=27654),
        "fade_duration_s": max(0.0, cfg.getfloat("general", "fade_duration_ms", fallback=350.0) / 1000.0),
        "fade_steps": max(1, cfg.getint("general", "fade_steps", fallback=14)),
        "heartbeat_timeout_s": max(2.0, cfg.getfloat("general", "heartbeat_timeout_s", fallback=8.0)),
        "enter_skip_guard_s": max(0.0, cfg.getfloat("general", "enter_skip_guard_s", fallback=2.5)),
        "station_change_skip": cfg.getboolean("general", "station_change_skip", fallback=True),
        "auto_launch": cfg.getboolean("general", "auto_launch", fallback=True),
        "auto_exit_on_game_close": cfg.getboolean("general", "auto_exit_on_game_close", fallback=True),
        "aumid_keywords": get_csv("player", "aumid_keywords", "汽水,soda,qishui,luna,bytedance"),
        "process_names": set(get_csv("player", "process_names", "sodamusic.exe,sodamusiclauncher.exe")),
        "launcher_path": Path(os.path.expandvars(launcher_raw)) if launcher_raw else None,
    }


CFG = load_config()

_handlers = [logging.FileHandler(LOG_PATH, encoding="utf-8")]
if sys.stdout is not None:
    _handlers.append(logging.StreamHandler(sys.stdout))

logging.basicConfig(
    level=logging.INFO,
    format="[%(asctime)s] %(levelname)s %(message)s",
    handlers=_handlers,
)
log = logging.getLogger("SodaRadio")


def is_player_running() -> bool:
    for p in psutil.process_iter(["name"]):
        try:
            name = (p.info["name"] or "").lower()
            if name in CFG["process_names"]:
                return True
        except (psutil.NoSuchProcess, psutil.AccessDenied):
            continue
    return False


def ensure_player_launched() -> bool:
    if is_player_running():
        return True
    if not CFG["auto_launch"]:
        return False
    launcher = CFG["launcher_path"]
    if launcher and launcher.exists():
        log.info("Launching music player: %s", launcher)
        subprocess.Popen([str(launcher)], creationflags=subprocess.DETACHED_PROCESS)
        return True
    return False


def get_player_audio_volumes():
    vols = []
    for s in AudioUtilities.GetAllSessions():
        if s.Process and s.Process.name().lower() in CFG["process_names"]:
            try:
                vols.append(s._ctl.QueryInterface(ISimpleAudioVolume))
            except Exception:
                pass
    return vols


def get_player_volume(default: float = 0.85) -> float:
    vols = get_player_audio_volumes()
    if not vols:
        return default
    try:
        v = float(vols[0].GetMasterVolume())
        return v if v > 0.05 else default
    except Exception:
        return default


def set_player_volume(level: float) -> None:
    level = max(0.0, min(1.0, float(level)))
    for vol in get_player_audio_volumes():
        try:
            vol.SetMasterVolume(level, None)
        except Exception:
            pass


async def fade_player_volume(start: float, end: float) -> None:
    dur = CFG["fade_duration_s"]
    steps = CFG["fade_steps"]
    if dur <= 0 or steps <= 1:
        set_player_volume(end)
        return
    step_s = dur / steps
    for i in range(1, steps + 1):
        val = start + (end - start) * (i / steps)
        set_player_volume(val)
        await asyncio.sleep(step_s)


async def find_player_session():
    mgr = await SessionManager.request_async()
    sessions = mgr.get_sessions()
    matched = None
    all_ids = []
    for s in sessions:
        aumid = (s.source_app_user_model_id or "").lower()
        all_ids.append(s.source_app_user_model_id or "")
        if any(k in aumid for k in CFG["aumid_keywords"]):
            matched = s
            break
    if matched is None:
        cur = mgr.get_current_session()
        if cur is not None:
            aumid = (cur.source_app_user_model_id or "").lower()
            if any(k in aumid for k in CFG["aumid_keywords"]) or is_player_running():
                matched = cur
    return matched, all_ids


async def update_now_playing(session) -> str:
    try:
        props = await session.try_get_media_properties_async()
        title = (props.title or "").strip()
        artist = (props.artist or "").strip()
        line = f"{title} - {artist}" if artist else title
        if line:
            NOW_PLAYING_PATH.write_text(line, encoding="utf-8")
        return line
    except Exception:
        return ""


def is_game_running() -> bool:
    for p in psutil.process_iter(["name"]):
        try:
            name = (p.info["name"] or "").lower()
            if name in ("larp.exe", "game_scarlett_master.exe", "victory.exe"):
                return True
        except (psutil.NoSuchProcess, psutil.AccessDenied):
            continue
    return False


class SodaRadioDaemon:
    def __init__(self):
        self.in_vehicle = False
        self.enabled = True
        self.saved_volume = 0.85
        self.last_heartbeat = 0.0
        self.last_enter_time = 0.0
        self.playing_by_mod = False
        self.saw_game = False
        self.shutdown_at = 0.0

    async def start_radio(self, reason: str):
        if not self.enabled:
            return
        ensure_player_launched()
        session, all_ids = await find_player_session()
        if session is None:
            log.warning("No SMTC session matched (seen: %s). Play one track once in your music app.", all_ids)
            return
        self.saved_volume = get_player_volume(self.saved_volume)
        set_player_volume(0.0)
        ok = await session.try_play_async()
        await fade_player_volume(0.0, self.saved_volume)
        self.playing_by_mod = True
        track = await update_now_playing(session)
        log.info("[%s] PLAY ok=%s vol=%.2f track=%s", reason, ok, self.saved_volume, track)

    async def stop_radio(self, reason: str):
        session, _ = await find_player_session()
        if session is None:
            self.playing_by_mod = False
            return
        cur_vol = get_player_volume(self.saved_volume)
        if cur_vol > 0.05:
            self.saved_volume = cur_vol
        await fade_player_volume(cur_vol, 0.0)
        ok = await session.try_pause_async()
        await asyncio.sleep(0.05)
        set_player_volume(self.saved_volume)
        self.playing_by_mod = False
        log.info("[%s] PAUSE ok=%s restored_vol=%.2f", reason, ok, self.saved_volume)

    async def skip_track(self, direction: str, reason: str):
        if not self.enabled:
            return
        session, _ = await find_player_session()
        if session is None:
            log.warning("[%s] Skip ignored: no matched SMTC session", reason)
            return
        if direction == "next":
            ok = await session.try_skip_next_async()
        else:
            ok = await session.try_skip_previous_async()
        await asyncio.sleep(0.25)
        track = await update_now_playing(session)
        log.info("[%s] SKIP %s ok=%s track=%s", reason, direction, ok, track)

    async def handle_event(self, payload: dict):
        ev = payload.get("event", "")
        self.last_heartbeat = time.monotonic()
        self.saw_game = True
        if ev != "shutdown":
            self.shutdown_at = 0.0

        if ev == "enter_vehicle":
            self.in_vehicle = True
            self.last_enter_time = time.monotonic()
            await self.start_radio("enter_vehicle")
        elif ev == "exit_vehicle":
            self.in_vehicle = False
            if self.playing_by_mod:
                await self.stop_radio("exit_vehicle")
        elif ev == "station_change":
            if not CFG["station_change_skip"]:
                return
            if (time.monotonic() - self.last_enter_time) < CFG["enter_skip_guard_s"]:
                log.info("[station_change] ignored (within %.1fs of enter_vehicle)", CFG["enter_skip_guard_s"])
                return
            await self.skip_track("next", ev)
        elif ev == "next_track":
            await self.skip_track("next", ev)
        elif ev == "prev_track":
            await self.skip_track("prev", ev)
        elif ev == "disable":
            self.enabled = False
            if self.playing_by_mod:
                await self.stop_radio("disabled")
        elif ev == "enable":
            self.enabled = True
            if self.in_vehicle:
                await self.start_radio("enabled")
        elif ev == "shutdown":
            self.in_vehicle = False
            self.shutdown_at = time.monotonic()
            if self.playing_by_mod:
                await self.stop_radio("game_shutdown")
        elif ev == "heartbeat":
            self.enabled = bool(payload.get("enabled", 1))
            in_v = bool(payload.get("in_vehicle", 0))
            if in_v and not self.in_vehicle and self.enabled:
                self.in_vehicle = True
                self.last_enter_time = time.monotonic()
                await self.start_radio("heartbeat_resync")
            elif not in_v and self.in_vehicle:
                self.in_vehicle = False
                if self.playing_by_mod:
                    await self.stop_radio("heartbeat_resync")

    async def run(self):
        queue: asyncio.Queue[bytes] = asyncio.Queue()

        class UdpProtocol(asyncio.DatagramProtocol):
            def datagram_received(self, data: bytes, addr):
                queue.put_nowait(data)

        loop = asyncio.get_running_loop()
        transport, _ = await loop.create_datagram_endpoint(
            UdpProtocol, local_addr=(CFG["udp_host"], CFG["udp_port"])
        )
        log.info("SodaRadio controller listening on udp://%s:%d (config=%s)", CFG["udp_host"], CFG["udp_port"], CONFIG_PATH)

        session, all_ids = await find_player_session()
        log.info("Startup SMTC sessions=%s matched=%s", all_ids, session.source_app_user_model_id if session else None)

        logged_first_hb = False
        try:
            while True:
                try:
                    data = await asyncio.wait_for(queue.get(), timeout=1.0)
                    text = data.decode("utf-8", errors="ignore").strip()
                    if text:
                        payload = json.loads(text)
                        if not logged_first_hb and payload.get("event") == "heartbeat":
                            log.info("First game heartbeat received: %s", payload)
                            logged_first_hb = True
                        await self.handle_event(payload)
                except asyncio.TimeoutError:
                    now = time.monotonic()
                    if (
                        CFG["auto_exit_on_game_close"]
                        and self.shutdown_at > 0
                        and (now - self.shutdown_at) >= 4.0
                        and not is_game_running()
                    ):
                        log.info("Game closed; exiting SodaRadio controller cleanly.")
                        break
                    if (
                        self.saw_game
                        and self.last_heartbeat > 0
                        and (now - self.last_heartbeat) > CFG["heartbeat_timeout_s"]
                    ):
                        if self.playing_by_mod:
                            log.info("Game heartbeat timed out; pausing music player")
                            self.in_vehicle = False
                            await self.stop_radio("heartbeat_timeout")
                        if CFG["auto_exit_on_game_close"] and not is_game_running():
                            log.info("Game process exited; shutting down SodaRadio controller.")
                            break
                except json.JSONDecodeError:
                    continue
                except Exception as exc:
                    log.exception("Loop error: %s", exc)
        finally:
            transport.close()


async def self_test():
    session, all_ids = await find_player_session()
    print(f"Config path:    {CONFIG_PATH}")
    print(f"Player running: {is_player_running()}")
    print(f"SMTC sessions:  {all_ids}")
    if session:
        info = session.get_playback_info()
        track = await update_now_playing(session)
        print(f"Matched AUMID:  {session.source_app_user_model_id}")
        print(f"Playback state: {info.playback_status}")
        print(f"Current track:  {track}")
    else:
        print("Matched AUMID:  None (open your music player and play any track once to register SMTC)")
    print(f"WASAPI sessions: {len(get_player_audio_volumes())}")


def main():
    CoInitialize()
    try:
        if "--test" in sys.argv:
            asyncio.run(self_test())
        else:
            asyncio.run(SodaRadioDaemon().run())
    except Exception:
        log.exception("Fatal error in SodaRadio controller")
        raise
    finally:
        CoUninitialize()


if __name__ == "__main__":
    main()

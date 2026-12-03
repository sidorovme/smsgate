"""
Firmware releases on GitHub: find the build to install over the air (/update).

CI (.github/workflows/firmware.yml) publishes a release per tag fw-vX.Y.Z with the image
and firmware.json = {version, file, sha256, size}.
"""

import logging

import requests

import config

log = logging.getLogger(__name__)

TAG_PREFIX = "fw-"


class FirmwareError(Exception):
    pass


def _get(url, **kwargs):
    resp = requests.get(url, timeout=15, headers={"Accept": "application/vnd.github+json"}, **kwargs)
    resp.raise_for_status()
    return resp.json()


def find_release(version=None):
    """
    Return {version, tag, url, sha256, size} of the newest firmware release,
    or of the given version ("v1.2.0" or "fw-v1.2.0"). Raises FirmwareError.
    """
    if version and not version.startswith(TAG_PREFIX):
        version = TAG_PREFIX + version
    try:
        releases = _get(f"https://api.github.com/repos/{config.FIRMWARE_REPO}/releases",
                        params={"per_page": 30})
    except requests.RequestException as e:
        raise FirmwareError(f"GitHub недоступен: {type(e).__name__}") from e

    for rel in releases:
        tag = rel.get("tag_name", "")
        if rel.get("draft") or not tag.startswith(TAG_PREFIX):
            continue
        if version is None and rel.get("prerelease"):
            continue
        if version is not None and tag != version:
            continue

        assets = {a["name"]: a["browser_download_url"] for a in rel.get("assets", [])}
        if "firmware.json" not in assets:
            raise FirmwareError(f"в релизе {tag} нет firmware.json")
        try:
            manifest = _get(assets["firmware.json"])
        except (requests.RequestException, ValueError) as e:
            raise FirmwareError(f"не удалось прочитать firmware.json: {type(e).__name__}") from e
        url = assets.get(manifest.get("file", ""))
        if not url or len(manifest.get("sha256", "")) != 64:
            raise FirmwareError(f"в релизе {tag} неполный firmware.json")
        return {
            "version": manifest["version"],
            "tag": tag,
            "url": url,
            "sha256": manifest["sha256"].lower(),
            "size": int(manifest.get("size", 0)),
        }

    raise FirmwareError(f"релиз {version} не найден" if version else "релизов прошивки нет")

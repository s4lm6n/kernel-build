# SPDX-License-Identifier: GPL-2.0-only
"""Seal a validated build and permit reuse only from the same trusted commit."""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import sys
import urllib.request

import config

REPO = "s4lm6n/kernel-build"
WORKFLOW = ".github/workflows/fingerprint-listener-kunit.yml"
API = "https://api.github.com/repos/" + REPO
MAX_IMAGE = 128 * 1024 * 1024
MAX_CONFIG = 1024 * 1024
MAX_META = 4096
MAX_ARCHIVE = 160 * 1024 * 1024
MAX_JSON = 2 * 1024 * 1024
NAMES = {"Image", "kernel.config", "provenance.json"}
BUILD_STEPS = ("Reconstruct and verify pinned source", "Build isolated test image",
               "Seal checked Image bundle", "Upload checked Image bundle")


def require(condition, label):
    if not condition:
        raise ValueError(label)


def positive(value):
    # GitHub artifact action uses JS numbers; reject lossy or noncanonical IDs.
    require(isinstance(value, str) and re.fullmatch(r"[1-9][0-9]{0,15}", value)
            and int(value) < 2**53, "invalid numeric ID")
    return int(value)


def natural(value):
    require(type(value) is int and 0 < value < 2**53, "invalid API ID")
    return value


def commit_sha(value):
    require(isinstance(value, str) and re.fullmatch(r"[0-9a-f]{40}", value),
            "invalid commit SHA")
    return value


def identity(run_id, attempt, sha, manifest):
    require(isinstance(manifest, str) and re.fullmatch(r"[0-9a-f]{64}", manifest),
            "invalid manifest hash")
    return {"format": 1, "repository": REPO, "workflow": WORKFLOW,
            "run_id": positive(str(run_id)), "run_attempt": positive(str(attempt)),
            "commit": commit_sha(sha), "manifest_sha256": manifest}


def regular(path, limit):
    st = path.lstat()
    require(stat.S_ISREG(st.st_mode) and 0 < st.st_size <= limit,
            "invalid bundle file size or type")
    return st.st_size


def digest(path, limit):
    size = regular(path, limit)
    h = hashlib.sha256()
    with path.open("rb") as stream:
        remaining = size
        while remaining:
            block = stream.read(min(remaining, 1024 * 1024))
            require(bool(block), "bundle file changed")
            h.update(block)
            remaining -= len(block)
        require(not stream.read(1), "bundle file changed")
    require(path.stat().st_size == size, "bundle file changed")
    return h.hexdigest()


def image_hash(path):
    regular(path, MAX_IMAGE)
    with path.open("rb") as stream:
        header = stream.read(64)
    require(len(header) == 64 and header[56:60] == b"ARM\x64", "not an arm64 Image")
    return digest(path, MAX_IMAGE)


def config_hash(path):
    regular(path, MAX_CONFIG)
    config.validate(path)
    return digest(path, MAX_CONFIG)


def exact_bundle(bundle):
    require(bundle.is_dir() and not bundle.is_symlink(), "invalid bundle directory")
    require({entry.name for entry in bundle.iterdir()} == NAMES,
            "unexpected or missing bundle file")


def metadata(bundle, expected):
    exact_bundle(bundle)
    return dict(expected, image_sha256=image_hash(bundle / "Image"),
                config_sha256=config_hash(bundle / "kernel.config"))


def seal(bundle, image, cfg, expected):
    # This is called only after the unchanged stage and verified build succeed.
    image_hash(image)
    config_hash(cfg)
    bundle.mkdir(mode=0o700)
    shutil.copyfile(image, bundle / "Image")
    shutil.copyfile(cfg, bundle / "kernel.config")
    (bundle / "provenance.json").write_text("{}\n", encoding="utf-8")
    meta = metadata(bundle, expected)
    (bundle / "provenance.json").write_text(
        json.dumps(meta, sort_keys=True, indent=2) + "\n", encoding="utf-8")
    verify(bundle, expected)


def verify(bundle, expected):
    actual = metadata(bundle, expected)
    path = bundle / "provenance.json"
    regular(path, MAX_META)
    raw = path.read_bytes()
    # Compare the exact canonical representation, including the manifest hash.
    require(raw == (json.dumps(actual, sort_keys=True, indent=2) + "\n").encode(),
            "bundle provenance or digest mismatch")


def same_run(run, run_id, sha):
    require(natural(run.get("id")) == run_id, "unexpected workflow run")
    require(run.get("event") == "workflow_dispatch" and
            run.get("head_branch") == "main" and run.get("head_sha") == sha and
            run.get("path") in (WORKFLOW, WORKFLOW + "@refs/heads/main") and
            (run.get("repository") or {}).get("full_name") == REPO and
            (run.get("head_repository") or {}).get("full_name") == REPO,
            "run is not the manual workflow on the identical main commit")
    return natural(run.get("workflow_id"))


def complete_list(result, key):
    entries = result.get(key)
    require(isinstance(entries, list) and type(result.get("total_count")) is int
            and result["total_count"] == len(entries) and len(entries) <= 100,
            "incomplete or invalid API list")
    return entries


def choose(get, previous_id, current_id, sha):
    previous_id, current_id = positive(previous_id), positive(current_id)
    sha = commit_sha(sha)
    require(previous_id != current_id, "cannot reuse current run")
    current = get(f"/actions/runs/{current_id}")
    past = get(f"/actions/runs/{previous_id}")
    require(same_run(current, current_id, sha) == same_run(past, previous_id, sha),
            "workflow ID mismatch")
    require(past.get("status") == "completed" and
            past.get("conclusion") in ("success", "failure"),
            "producer run must be completed")
    attempt = natural(past.get("run_attempt"))
    jobs = complete_list(get(f"/actions/runs/{previous_id}/attempts/{attempt}/jobs?per_page=100"), "jobs")
    require(len(jobs) == 1 and jobs[0].get("name") == "listener" and
            jobs[0].get("status") == "completed", "unexpected producer job")
    job_steps = jobs[0].get("steps")
    require(isinstance(job_steps, list), "missing producer steps")
    for name in BUILD_STEPS:
        matching = [step for step in job_steps if step.get("name") == name]
        require(len(matching) == 1 and matching[0].get("status") == "completed"
                and matching[0].get("conclusion") == "success",
                "producer did not complete checked build and upload")
    artifacts = complete_list(get(f"/actions/runs/{previous_id}/artifacts?per_page=100"), "artifacts")
    name = f"listener019-arm64-image-{attempt}"
    found = [item for item in artifacts if item.get("name") == name]
    require(len(found) == 1, "missing or ambiguous producer artifact")
    item = found[0]
    require(item.get("expired") is False and type(item.get("size_in_bytes")) is int
            and 0 < item["size_in_bytes"] <= MAX_ARCHIVE, "artifact expired or oversized")
    return {"artifact_id": natural(item.get("id")), "run_id": previous_id,
            "run_attempt": attempt}


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        # Never forward the runner token to another host.
        return None


def github_get(path):
    req = urllib.request.Request(API + path, headers={
        "Authorization": "Bearer " + os.environ["GH_TOKEN"],
        "Accept": "application/vnd.github+json",
        "X-GitHub-Api-Version": "2022-11-28",
    })
    opener = urllib.request.build_opener(NoRedirect())
    with opener.open(req, timeout=10) as response:
        raw = response.read(MAX_JSON + 1)
    require(len(raw) <= MAX_JSON, "oversized API response")
    return json.loads(raw)


def main(mode):
    require(os.environ["GITHUB_REPOSITORY"] == REPO and
            os.environ["GITHUB_REF"] == "refs/heads/main", "wrong repository or branch")
    sha = commit_sha(os.environ["GITHUB_SHA"])
    work = Path(os.environ["WORK"])
    manifest = digest(Path(os.environ["TESTS"]) / "SHA256SUMS", MAX_META)
    if mode == "select":
        selected = choose(github_get, os.environ["REUSE_RUN_ID"],
                          os.environ["GITHUB_RUN_ID"], sha)
        with Path(os.environ["GITHUB_OUTPUT"]).open("a", encoding="utf-8") as output:
            for key, value in selected.items():
                print(f"{key}={value}", file=output)
        print("Verified previous checked build and artifact provenance")
        return
    if mode == "seal":
        ident = identity(os.environ["GITHUB_RUN_ID"], os.environ["GITHUB_RUN_ATTEMPT"], sha, manifest)
        seal(work / "image-bundle", work / "out/arch/arm64/boot/Image",
             work / "out/.config", ident)
        print("Sealed verified ARM64 Image and effective config")
        return
    if mode == "verify":
        ident = identity(os.environ["PRODUCER_RUN_ID"], os.environ["PRODUCER_RUN_ATTEMPT"], sha, manifest)
        verify(work / "image-bundle", ident)
        print("Image, config, provenance and source manifest verified")
        return
    raise ValueError("unknown artifact mode")


if __name__ == "__main__":
    try:
        main(sys.argv[1])
    except (OSError, ValueError, TypeError, KeyError, IndexError, AttributeError):
        # No API bodies, artifact content or credentials are printed on failure.
        print("Checked Image artifact validation failed", file=sys.stderr)
        sys.exit(1)

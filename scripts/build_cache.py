#!/usr/bin/env python3
"""Shared sccache/S3 object-cache configuration for local builds.

Every local PlatformIO environment that loads this script wraps C/C++
compilations with sccache, and helper scripts reuse its configuration for the
simulator, host unit tests, web-preview and native-app builds. GitHub Actions
builds are intentionally excluded. Linking, archiving, assembly, images, test
execution and generated assets are not cached.

Configuration reuses the existing S3 publishing environment variables:
  AWS_BUCKET_NAME, AWS_USER_ID, AWS_USER_KEY
Optional:
  AWS_REGION / AWS_DEFAULT_REGION (auto-discovered when absent)
  AWS_ENDPOINT_URL / S3_ENDPOINT_URL
  SCCACHE_DIR (defaults to an ephemeral directory under the system temp dir)
  SCCACHE_CACHE_SIZE (defaults to 2G)

Set CROSSPOINT_OBJECT_CACHE=0 to disable the cache explicitly. Missing sccache,
missing S3 configuration, an unavailable bucket region or an unreachable cache
backend all fail open: the build continues without the cache and prints one
non-sensitive notice.
"""

from __future__ import annotations

import json
import os
import re
import shlex
import shutil
import socket
import subprocess
import sys
import tempfile
from urllib.parse import urlsplit

DISABLE_ENV = "CROSSPOINT_OBJECT_CACHE"
CACHE_PREFIX = "build-cache/crosspoint/v1"
CACHE_CHAIN = "disk,s3"
DEFAULT_SCCACHE_DIR = os.path.join(tempfile.gettempdir(), "sccache")
DEFAULT_CACHE_SIZE = "2G"
WRITE_ERROR_POLICY = "ignore"
READ_TIMEOUT_SECS = "10"
NOTICE_PREFIX = "[build-cache]"
DISABLED_VALUES = frozenset({"0", "false", "no", "off"})


def _clean(value: str | None) -> str:
    return (value or "").strip()


def _disabled_flag(value: str | None) -> bool:
    return _clean(value).lower() in DISABLED_VALUES


def is_cache_env(pioenv: str | None) -> bool:
    return bool(pioenv)


def is_github_actions(environ: dict[str, str]) -> bool:
    return _clean(environ.get("GITHUB_ACTIONS")).lower() in ("1", "true", "yes")


def _discover_bucket_region_with_boto3(
    bucket: str,
    access_key: str,
    secret_key: str,
    endpoint_url: str | None = None,
) -> str | None:
    try:
        import boto3
    except ImportError:
        return None

    session = boto3.session.Session(
        aws_access_key_id=access_key,
        aws_secret_access_key=secret_key,
    )
    kwargs = {"region_name": "us-east-1"}
    if endpoint_url:
        kwargs["endpoint_url"] = endpoint_url
    probe = session.client("s3", **kwargs)
    try:
        location = probe.get_bucket_location(Bucket=bucket)
        discovered = location.get("LocationConstraint") or "us-east-1"
        if discovered == "EU":
            discovered = "eu-west-1"
        return discovered
    except Exception as exc:
        response = getattr(exc, "response", None)
        discovered = None
        if isinstance(response, dict):
            headers = response.get("ResponseMetadata", {}).get("HTTPHeaders", {})
            discovered = headers.get("x-amz-bucket-region")
        return discovered or None


def _discover_region_with_python(
    python: str,
    bucket: str,
    access_key: str,
    secret_key: str,
    endpoint_url: str | None = None,
) -> str | None:
    """Discover with a Python that has boto3 when PlatformIO's venv lacks it."""
    probe_script = """\
import json
import sys

try:
    import boto3
except ImportError:
    raise SystemExit(3)

config = json.load(sys.stdin)
session = boto3.session.Session(
    aws_access_key_id=config["access_key"],
    aws_secret_access_key=config["secret_key"],
)
kwargs = {"region_name": "us-east-1"}
if config.get("endpoint_url"):
    kwargs["endpoint_url"] = config["endpoint_url"]
client = session.client("s3", **kwargs)
try:
    location = client.get_bucket_location(Bucket=config["bucket"])
    region = location.get("LocationConstraint") or "us-east-1"
except Exception as exc:
    response = getattr(exc, "response", None)
    headers = {}
    if isinstance(response, dict):
        headers = response.get("ResponseMetadata", {}).get("HTTPHeaders", {})
    region = headers.get("x-amz-bucket-region")
if region == "EU":
    region = "eu-west-1"
sys.stdout.write(region or "")
"""
    payload = json.dumps(
        {
            "bucket": bucket,
            "access_key": access_key,
            "secret_key": secret_key,
            "endpoint_url": endpoint_url,
        }
    )
    try:
        proc = subprocess.run(
            [python, "-c", probe_script],
            input=payload,
            text=True,
            capture_output=True,
            timeout=15,
            check=False,
        )
    except (OSError, subprocess.SubprocessError):
        return None
    if proc.returncode != 0:
        return None
    region = proc.stdout.strip()
    return region or None


def discover_bucket_region(
    bucket: str,
    access_key: str,
    secret_key: str,
    endpoint_url: str | None = None,
) -> str | None:
    """Discover the bucket region the same way publish_firmware_s3.py does."""
    if endpoint_url:
        return "us-east-1"
    direct = _discover_bucket_region_with_boto3(
        bucket, access_key, secret_key, endpoint_url
    )
    if direct:
        return direct

    current = os.path.abspath(sys.executable)
    candidates = []
    for candidate in (shutil.which("python3"), "/usr/bin/python3"):
        if candidate and os.path.abspath(candidate) != current:
            if candidate not in candidates:
                candidates.append(candidate)
    for candidate in candidates:
        discovered = _discover_region_with_python(
            candidate, bucket, access_key, secret_key, endpoint_url
        )
        if discovered:
            return discovered
    return None


def resolve_region(
    environ: dict[str, str],
    bucket: str,
    access_key: str,
    secret_key: str,
    endpoint_url: str | None,
    discover_region,
) -> str | None:
    region = _clean(environ.get("AWS_REGION")) or _clean(environ.get("AWS_DEFAULT_REGION"))
    if region:
        return region
    if endpoint_url:
        return "us-east-1"
    if discover_region is None:
        return None
    try:
        discovered = discover_region(bucket, access_key, secret_key, endpoint_url)
    except Exception:
        return None
    return _clean(discovered) if isinstance(discovered, str) else None


def _endpoint_target(endpoint_url: str | None, region: str) -> tuple[str, int] | None:
    if endpoint_url:
        candidate = endpoint_url if "://" in endpoint_url else f"http://{endpoint_url}"
        try:
            parts = urlsplit(candidate)
            host = parts.hostname
            port = parts.port or (443 if parts.scheme == "https" else 80)
        except ValueError:
            return None
        return (host, port) if host else None
    return f"s3.{region}.amazonaws.com", 443


def tcp_probe(host: str, port: int, timeout: float = 3.0) -> bool:
    try:
        with socket.create_connection((host, port), timeout=timeout):
            return True
    except OSError:
        return False


def probe_backend(endpoint_url: str | None, region: str) -> bool:
    target = _endpoint_target(endpoint_url, region)
    if target is None:
        return False
    return tcp_probe(*target)


def build_environment(
    environ: dict[str, str],
    project_root: str,
    sccache_path: str | None,
    discover_region=discover_bucket_region,
    probe_backend_fn=probe_backend,
) -> tuple[bool, dict[str, str], str]:
    """Return (enabled, environment updates, one-line non-sensitive notice)."""
    if _disabled_flag(environ.get(DISABLE_ENV)):
        return False, {}, "object cache disabled by CROSSPOINT_OBJECT_CACHE"
    if is_github_actions(environ):
        return False, {}, "object cache disabled in GitHub Actions"
    if not sccache_path:
        return False, {}, "sccache not found; building without object cache"

    bucket = _clean(environ.get("AWS_BUCKET_NAME"))
    access_key = _clean(environ.get("AWS_USER_ID"))
    secret_key = _clean(environ.get("AWS_USER_KEY"))
    if not (bucket and access_key and secret_key):
        return (
            False,
            {},
            "S3 object cache disabled: set AWS_BUCKET_NAME, AWS_USER_ID and AWS_USER_KEY",
        )

    endpoint_url = _clean(environ.get("AWS_ENDPOINT_URL")) or _clean(
        environ.get("S3_ENDPOINT_URL")
    )
    region = resolve_region(
        environ, bucket, access_key, secret_key, endpoint_url, discover_region
    )
    if not region:
        return (
            False,
            {},
            "S3 object cache disabled: bucket region unavailable; set AWS_REGION",
        )

    try:
        reachable = bool(probe_backend_fn(endpoint_url, region))
    except Exception:
        reachable = False
    if not reachable:
        return False, {}, "S3 object cache disabled: cache backend unreachable"

    updates = {
        "AWS_ACCESS_KEY_ID": access_key,
        "AWS_SECRET_ACCESS_KEY": secret_key,
        "SCCACHE_BUCKET": bucket,
        "SCCACHE_REGION": region,
        "SCCACHE_S3_KEY_PREFIX": CACHE_PREFIX,
        "SCCACHE_BASEDIRS": os.path.abspath(project_root),
        "SCCACHE_MULTILEVEL_CHAIN": CACHE_CHAIN,
        "SCCACHE_MULTILEVEL_WRITE_ERROR_POLICY": WRITE_ERROR_POLICY,
        "SCCACHE_IGNORE_SERVER_IO_ERROR": "1",
        "SCCACHE_CACHE_READ_TIMEOUT_SECS": READ_TIMEOUT_SECS,
        "SCCACHE_DIR": _clean(environ.get("SCCACHE_DIR")) or DEFAULT_SCCACHE_DIR,
        "SCCACHE_CACHE_SIZE": _clean(environ.get("SCCACHE_CACHE_SIZE"))
        or DEFAULT_CACHE_SIZE,
    }
    if endpoint_url:
        updates["SCCACHE_ENDPOINT"] = endpoint_url
    return (
        True,
        updates,
        f"object cache enabled via sccache (S3 prefix {CACHE_PREFIX})",
    )


def _wrap_compiler(command: object, compiler_var: str, wrapper: str) -> object:
    if not isinstance(command, str) or not command:
        return command
    if f"{wrapper} {compiler_var}" in command:
        return command
    name = compiler_var.lstrip("$")
    pattern = re.compile(r"\$\{" + re.escape(name) + r"\}|\$" + re.escape(name) + r"(?![A-Za-z0-9_])")
    wrapped, count = pattern.subn(f"{wrapper} {compiler_var}", command, count=1)
    return wrapped if count else command


def _script_dir() -> str | None:
    try:
        return os.path.dirname(os.path.abspath(__file__))
    except NameError:
        return None


def compiler_launcher_path(project_root: str | None = None) -> str | None:
    candidates = []
    if project_root:
        candidates.append(os.path.join(project_root, "scripts", "sccache_compiler.py"))
    script_dir = _script_dir()
    if script_dir:
        candidates.append(os.path.join(script_dir, "sccache_compiler.py"))
    for candidate in candidates:
        if os.path.isfile(candidate):
            return candidate
    return candidates[0] if candidates else None


def compiler_launcher_command(project_root: str | None = None) -> str | None:
    launcher = compiler_launcher_path(project_root)
    return shlex.quote(launcher) if launcher else None


def make_wrapped_commands(
    cccom: object, cxxcom: object, wrapper: str | None = None
) -> dict[str, str] | None:
    wrapper = wrapper or compiler_launcher_command()
    if not wrapper:
        return None
    wrapped_c = _wrap_compiler(cccom, "$CC", wrapper)
    wrapped_cxx = _wrap_compiler(cxxcom, "$CXX", wrapper)
    if (
        not isinstance(wrapped_c, str)
        or not isinstance(wrapped_cxx, str)
        or f"{wrapper} $CC" not in wrapped_c
        or f"{wrapper} $CXX" not in wrapped_cxx
    ):
        return None
    return {"CCCOM": wrapped_c, "CXXCOM": wrapped_cxx}


def _prepare_cache_dir(updates: dict[str, str]) -> bool:
    cache_dir = updates.get("SCCACHE_DIR")
    if not cache_dir:
        return True
    try:
        os.makedirs(cache_dir, exist_ok=True)
        return True
    except OSError:
        return False


def configure_process_environment(
    project_root: str | None = None,
    environ: dict[str, str] | None = None,
) -> tuple[bool, str | None, str]:
    """Configure sccache for a non-PlatformIO Python build helper.

    Returns (enabled, compiler_launcher_path, one-line non-sensitive notice).
    The supplied environment (default os.environ) is updated in place when the
    cache is enabled so child compiler processes inherit the configuration.
    The returned launcher is the fail-open sccache compiler wrapper.
    """
    target = os.environ if environ is None else environ
    root = project_root
    if not root:
        script_dir = _script_dir()
        root = (
            os.path.dirname(script_dir)
            if script_dir
            else os.path.dirname(os.path.dirname(os.path.abspath(sys.argv[0])))
        )
    sccache_path = shutil.which("sccache", path=target.get("PATH"))
    enabled, updates, notice = build_environment(
        target,
        root,
        sccache_path,
    )
    if not enabled:
        return False, None, notice
    launcher = compiler_launcher_path(root)
    if not launcher:
        return False, None, "compiler launcher unavailable; building without object cache"
    if not _prepare_cache_dir(updates):
        return False, None, "SCCACHE_DIR unavailable; building without object cache"
    target.update(updates)
    return True, launcher, notice


def _wrap_native_compile(build_env, node):
    """Wrap native-platform compiles after PlatformIO reloads gcc/g++.

    The PlatformIO native builder replaces the default environment's compiler
    tools during its build script, after pre-scripts have run. This build
    middleware updates the actual build environment in place on its first
    source node and returns the node unchanged so other middlewares still see
    the original source node.
    """
    if build_env.get("__CROSSPOINT_OBJECT_CACHE_WRAPPED"):
        return node
    project_root = build_env.subst("$PROJECT_DIR") or os.getcwd()
    wrapper = compiler_launcher_command(project_root)
    wrapped = (
        make_wrapped_commands(
            build_env.get("CCCOM"), build_env.get("CXXCOM"), wrapper=wrapper
        )
        if wrapper
        else None
    )
    if wrapped is not None and (
        build_env.get("CCCOM") != wrapped["CCCOM"]
        or build_env.get("CXXCOM") != wrapped["CXXCOM"]
    ):
        build_env.Replace(CCCOM=wrapped["CCCOM"], CXXCOM=wrapped["CXXCOM"])
    build_env["__CROSSPOINT_OBJECT_CACHE_WRAPPED"] = 1
    return node


def configure_scons_env(env, source_environ: dict[str, str] | None = None) -> bool:
    if not is_cache_env(env.get("PIOENV")):
        return False

    project_root = env.subst("$PROJECT_DIR") or os.getcwd()
    environ = source_environ if source_environ is not None else os.environ
    enabled, updates, notice = build_environment(
        environ,
        project_root,
        shutil.which("sccache"),
    )
    if not enabled:
        print(f"{NOTICE_PREFIX} {notice}")
        return False

    wrapper = compiler_launcher_command(project_root)
    wrapped = (
        make_wrapped_commands(
            env.get("CCCOM"), env.get("CXXCOM"), wrapper=wrapper
        )
        if wrapper
        else None
    )
    if wrapped is None:
        print(
            f"{NOTICE_PREFIX} object cache disabled: PlatformIO compiler commands unavailable"
        )
        return False

    if not _prepare_cache_dir(updates):
        print(
            f"{NOTICE_PREFIX} SCCACHE_DIR unavailable; building without object cache"
        )
        return False

    for key, value in updates.items():
        os.environ[key] = value
    action_env = env.get("ENV")
    if isinstance(action_env, dict):
        action_env.update(updates)
    else:
        env.Append(ENV=dict(updates))
    env.Replace(CCCOM=wrapped["CCCOM"], CXXCOM=wrapped["CXXCOM"])
    if env.get("PIOPLATFORM") == "native":
        env.AddBuildMiddleware(_wrap_native_compile)
    print(f"{NOTICE_PREFIX} {notice}")
    return True


def run_self_test() -> None:
    secret_bucket = "unit-test-bucket-value"
    secret_access = "unit-test-access-value"
    secret_secret = "unit-test-secret-value"
    secret_endpoint = "http://unit-test-endpoint.invalid:9000"
    base_env = {
        "AWS_BUCKET_NAME": secret_bucket,
        "AWS_USER_ID": secret_access,
        "AWS_USER_KEY": secret_secret,
        "AWS_ENDPOINT_URL": secret_endpoint,
    }
    secrets = (secret_bucket, secret_access, secret_secret, secret_endpoint)
    root = "/tmp/crosspoint-test-checkout"

    def no_discovery(*_args):
        raise AssertionError("region discovery should not run")

    def no_probe(*_args):
        raise AssertionError("backend probe should not run")

    def assert_no_secrets(notice: str) -> None:
        for value in secrets:
            assert value not in notice, "notice leaked a sensitive value"

    # Env mapping, prefix/basedirs config, and preservation of existing disk settings.
    enabled, updates, notice = build_environment(
        base_env,
        root,
        "/usr/local/bin/sccache",
        discover_region=no_discovery,
        probe_backend_fn=lambda endpoint, region: True,
    )
    assert enabled, notice
    assert updates["AWS_ACCESS_KEY_ID"] == secret_access
    assert updates["AWS_SECRET_ACCESS_KEY"] == secret_secret
    assert updates["SCCACHE_BUCKET"] == secret_bucket
    assert updates["SCCACHE_REGION"] == "us-east-1"
    assert updates["SCCACHE_ENDPOINT"] == secret_endpoint
    assert updates["SCCACHE_S3_KEY_PREFIX"] == "build-cache/crosspoint/v1"
    assert updates["SCCACHE_BASEDIRS"] == root
    assert updates["SCCACHE_MULTILEVEL_CHAIN"] == "disk,s3"
    assert updates["SCCACHE_MULTILEVEL_WRITE_ERROR_POLICY"] == "ignore"
    assert updates["SCCACHE_IGNORE_SERVER_IO_ERROR"] == "1"
    assert updates["SCCACHE_DIR"] == DEFAULT_SCCACHE_DIR
    assert updates["SCCACHE_CACHE_SIZE"] == DEFAULT_CACHE_SIZE
    preserved_env = dict(base_env)
    preserved_env["SCCACHE_DIR"] = "/tmp/custom-cache"
    preserved_env["SCCACHE_CACHE_SIZE"] = "3G"
    enabled, updates, notice = build_environment(
        preserved_env,
        root,
        "/usr/local/bin/sccache",
        discover_region=no_discovery,
        probe_backend_fn=lambda endpoint, region: True,
    )
    assert enabled, notice
    assert updates["SCCACHE_DIR"] == "/tmp/custom-cache"
    assert updates["SCCACHE_CACHE_SIZE"] == "3G"
    assert_no_secrets(notice)

    # Explicit region variables bypass discovery.
    for key in ("AWS_REGION", "AWS_DEFAULT_REGION"):
        env = dict(base_env)
        env.pop("AWS_ENDPOINT_URL")
        env[key] = "eu-west-1"
        enabled, updates, notice = build_environment(
            env,
            root,
            "/usr/bin/sccache",
            discover_region=no_discovery,
            probe_backend_fn=lambda endpoint, region: region == "eu-west-1",
        )
        assert enabled, notice
        assert updates["SCCACHE_REGION"] == "eu-west-1"
        assert "SCCACHE_ENDPOINT" not in updates
        assert_no_secrets(notice)

    # Auto-discovery when no region and no custom endpoint is provided.
    discovery_env = {
        "AWS_BUCKET_NAME": secret_bucket,
        "AWS_USER_ID": secret_access,
        "AWS_USER_KEY": secret_secret,
    }
    discovery_calls = []

    def discover(bucket, access, secret, endpoint):
        discovery_calls.append((bucket, access, secret, endpoint))
        return "ap-south-1"

    enabled, updates, notice = build_environment(
        discovery_env,
        root,
        "/usr/bin/sccache",
        discover_region=discover,
        probe_backend_fn=lambda endpoint, region: True,
    )
    assert enabled, notice
    assert updates["SCCACHE_REGION"] == "ap-south-1"
    assert discovery_calls == [(secret_bucket, secret_access, secret_secret, "")]
    assert_no_secrets(notice)

    # Fail-open conditions.
    disabled_env = dict(base_env)
    disabled_env["CROSSPOINT_OBJECT_CACHE"] = "0"
    enabled, updates, notice = build_environment(
        disabled_env,
        root,
        "/usr/bin/sccache",
        discover_region=no_discovery,
        probe_backend_fn=no_probe,
    )
    assert not enabled and updates == {}
    assert "CROSSPOINT_OBJECT_CACHE" in notice
    assert_no_secrets(notice)

    github_env = dict(base_env)
    github_env["GITHUB_ACTIONS"] = "true"
    enabled, updates, notice = build_environment(
        github_env,
        root,
        "/usr/bin/sccache",
        discover_region=no_discovery,
        probe_backend_fn=no_probe,
    )
    assert not enabled and updates == {}
    assert "GitHub Actions" in notice
    assert_no_secrets(notice)

    enabled, updates, notice = build_environment(
        base_env,
        root,
        None,
        discover_region=no_discovery,
        probe_backend_fn=no_probe,
    )
    assert not enabled and updates == {}
    assert "sccache not found" in notice
    assert_no_secrets(notice)

    for missing in ("AWS_BUCKET_NAME", "AWS_USER_ID", "AWS_USER_KEY"):
        env = dict(base_env)
        env.pop(missing)
        enabled, updates, notice = build_environment(
            env,
            root,
            "/usr/bin/sccache",
            discover_region=no_discovery,
            probe_backend_fn=no_probe,
        )
        assert not enabled and updates == {}
        assert missing in notice
        assert_no_secrets(notice)

    enabled, updates, notice = build_environment(
        discovery_env,
        root,
        "/usr/bin/sccache",
        discover_region=lambda *_: None,
        probe_backend_fn=no_probe,
    )
    assert not enabled and updates == {}
    assert "region unavailable" in notice
    assert_no_secrets(notice)

    enabled, updates, notice = build_environment(
        base_env,
        root,
        "/usr/bin/sccache",
        discover_region=no_discovery,
        probe_backend_fn=lambda endpoint, region: False,
    )
    assert not enabled and updates == {}
    assert "unreachable" in notice
    assert_no_secrets(notice)

    # Every local PlatformIO environment that loads the script is eligible.
    for env_name in (
        "x4pro",
        "x4pro-gh_release",
        "x4pro-gh_release_rc",
        "default",
        "simulator",
        "simulator_x4_pro",
    ):
        assert is_cache_env(env_name)
    assert not is_cache_env(None)

    # Wrapping touches CCCOM/CXXCOM only and leaves compiler/linker/assembler vars intact.
    commands = {
        "CCCOM": "${TEMPFILE('$CC -o $TARGET -c $CFLAGS $CCFLAGS $_CCCOMCOM $SOURCES','$CCCOMSTR')}",
        "CXXCOM": "${TEMPFILE('$CXX -o $TARGET -c $CXXFLAGS $CCFLAGS $_CCCOMCOM $SOURCES','$CXXCOMSTR')}",
        "ASCOM": "${TEMPFILE('$AS $ASFLAGS -o $TARGET $SOURCES','$ASCOMSTR')}",
        "ASPPCOM": "${TEMPFILE('$CC $ASPPFLAGS $CPPFLAGS $_CPPDEFFLAGS $_CPPINCFLAGS -c -o $TARGET $SOURCES','$ASPPCOMSTR')}",
        "LINKCOM": "${TEMPFILE('$LINK -o $TARGET $LINKFLAGS $__RPATH $SOURCES $_LIBDIRFLAGS $_LIBFLAGS','$LINKCOMSTR')}",
        "ARCOM": "$AR $ARFLAGS $TARGET $SOURCES",
    }
    launcher = compiler_launcher_command()
    assert launcher
    wrapped = make_wrapped_commands(commands["CCCOM"], commands["CXXCOM"])
    assert wrapped is not None
    assert f"{launcher} $CC " in wrapped["CCCOM"]
    assert f"{launcher} $CXX " in wrapped["CXXCOM"]
    assert "$CCCOMSTR" in wrapped["CCCOM"]
    assert "$CXXCOMSTR" in wrapped["CXXCOM"]
    assert "$AS " in commands["ASCOM"] and "sccache" not in commands["ASCOM"]
    assert "$CC " in commands["ASPPCOM"] and "sccache" not in commands["ASPPCOM"]
    assert "$LINK" in commands["LINKCOM"] and "sccache" not in commands["LINKCOM"]
    assert "sccache" not in commands["ARCOM"]
    assert make_wrapped_commands(wrapped["CCCOM"], wrapped["CXXCOM"]) == wrapped
    assert make_wrapped_commands("", "") is None

    # The compiler launcher wrapper passes through normal cache results,
    # falls back directly on sccache infrastructure failures, and does not
    # retry normal compiler failures.
    with tempfile.TemporaryDirectory() as tmp:
        tmp_path = os.path.join(tmp)
        bin_dir = os.path.join(tmp_path, "bin")
        os.makedirs(bin_dir)
        fake_sccache = os.path.join(bin_dir, "sccache")
        fake_compiler = os.path.join(tmp_path, "fake-compiler")
        sccache_log = os.path.join(tmp_path, "sccache.log")
        sccache_args_log = os.path.join(tmp_path, "sccache-args.log")
        compiler_log = os.path.join(tmp_path, "compiler.log")
        compiler_args_log = os.path.join(tmp_path, "compiler-args.log")
        with open(fake_sccache, "w", encoding="utf-8") as f:
            f.write(
                """#!/bin/sh
printf 'INVOKE\n' >> "$FAKE_SCCACHE_LOG"
printf '%s\n' "$@" >> "$FAKE_SCCACHE_ARGS_LOG"
mode="${FAKE_SCCACHE_MODE:-ok}"
if [ "$mode" = "ok" ]; then
  printf 'cache-stdout\n'
  printf 'cache-stderr\n' >&2
  exit 0
fi
if [ "$mode" = "fatal" ]; then
  printf 'sccache: encountered fatal error\n' >&2
  printf "sccache: error: while hashing the input file 'x.c': No such file or directory\n" >&2
  exit 2
fi
if [ "$mode" = "passthrough" ]; then
  compiler="$1"
  shift
  exec "$compiler" "$@"
fi
exit 99
"""
            )
        with open(fake_compiler, "w", encoding="utf-8") as f:
            f.write(
                """#!/bin/sh
printf 'INVOKE\n' >> "$FAKE_COMPILER_LOG"
printf '%s\n' "$@" >> "$FAKE_COMPILER_ARGS_LOG"
printf 'compiler-stdout\n'
printf 'compiler-stderr\n' >&2
exit "${FAKE_COMPILER_EXIT:-0}"
"""
            )
        os.chmod(fake_sccache, 0o755)
        os.chmod(fake_compiler, 0o755)

        def launcher_invocations(path: str) -> int:
            if not os.path.exists(path):
                return 0
            with open(path, "r", encoding="utf-8") as f:
                return f.read().count("INVOKE")

        def read_lines(path: str) -> list[str]:
            if not os.path.exists(path):
                return []
            with open(path, "r", encoding="utf-8") as f:
                return f.read().splitlines()

        def clear_logs() -> None:
            for path in (
                sccache_log,
                sccache_args_log,
                compiler_log,
                compiler_args_log,
            ):
                try:
                    os.remove(path)
                except FileNotFoundError:
                    pass

        def run_launcher(mode: str, compiler_exit: str = "0") -> tuple[subprocess.CompletedProcess, list[str]]:
            clear_logs()
            env = dict(os.environ)
            env.update(
                {
                    "PATH": bin_dir + os.pathsep + env.get("PATH", ""),
                    "FAKE_SCCACHE_MODE": mode,
                    "FAKE_SCCACHE_LOG": sccache_log,
                    "FAKE_SCCACHE_ARGS_LOG": sccache_args_log,
                    "FAKE_COMPILER_LOG": compiler_log,
                    "FAKE_COMPILER_ARGS_LOG": compiler_args_log,
                    "FAKE_COMPILER_EXIT": compiler_exit,
                    "AWS_USER_KEY": secret_secret,
                }
            )
            compiler_args = [
                "-c",
                "source file.c",
                "-o",
                "out.o",
                "-DNAME=a b",
            ]
            proc = subprocess.run(
                [launcher_path, fake_compiler, *compiler_args],
                env=env,
                capture_output=True,
                check=False,
            )
            return proc, compiler_args

        launcher_path = compiler_launcher_path()
        assert launcher_path
        assert os.access(launcher_path, os.X_OK), "compiler launcher is not executable"

        normal, args = run_launcher("ok")
        assert normal.returncode == 0, normal.stderr
        assert normal.stdout == b"cache-stdout\n"
        assert normal.stderr == b"cache-stderr\n"
        assert launcher_invocations(sccache_log) == 1
        assert read_lines(sccache_args_log) == [fake_compiler, *args]
        assert launcher_invocations(compiler_log) == 0

        fatal, args = run_launcher("fatal", compiler_exit="7")
        assert fatal.returncode == 7, fatal.stderr
        assert fatal.stdout == b"compiler-stdout\n"
        assert b"compiler-stderr\n" in fatal.stderr
        assert launcher_invocations(sccache_log) == 1
        assert launcher_invocations(compiler_log) == 1
        assert read_lines(compiler_args_log) == args
        fatal_stderr = fatal.stderr.decode("utf-8", "replace")
        warnings = [line for line in fatal_stderr.splitlines() if NOTICE_PREFIX in line]
        assert len(warnings) == 1, fatal_stderr
        assert "retrying this compile directly" in warnings[0]
        assert "sccache: encountered fatal error" not in fatal_stderr
        assert secret_secret not in fatal_stderr

        compiler_error, args = run_launcher("passthrough", compiler_exit="3")
        assert compiler_error.returncode == 3, compiler_error.stderr
        assert compiler_error.stdout == b"compiler-stdout\n"
        assert compiler_error.stderr == b"compiler-stderr\n"
        assert launcher_invocations(sccache_log) == 1
        assert launcher_invocations(compiler_log) == 1
        assert NOTICE_PREFIX.encode() not in compiler_error.stderr


def _platformio_main() -> bool:
    try:
        Import("env")  # noqa: F821 -- provided by PlatformIO at script load
    except NameError:
        return False
    configure_scons_env(env)  # noqa: F821
    return True


if "--self-test" in sys.argv:
    run_self_test()
    print("build_cache.py self-test passed")
    raise SystemExit(0)

_platformio_main()

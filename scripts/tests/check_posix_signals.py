#!/usr/bin/env python3
"""Pin the three realtime commands' POSIX signal sets and run's crash handler."""

import argparse
import re
import resource
import signal
import subprocess
import sys
import tempfile
import time
from contextlib import contextmanager
from pathlib import Path

from rpc_test_support import Server, require, wait_for

# Time an ignored signal is given to end the process wrongly. It is at least five
# main-loop periods of each command: run sleeps 100 ms (apps/rtkrcv/rtkrcv.c, main
# loop of mrtk_run), idle cssr2rtcm3 sleeps 100 ms (its main loop), and relay
# sleeps its -d interval, 10 ms here. A correct process never ends, so a longer
# wait under load cannot make the check fail.
IGNORED_SIGNAL_WAIT = 0.5


def child_limits():
    """Exercise re-raising SIGSEGV without leaving a core file on the host."""
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))


def ignored_signal(process, sig):
    """Wait IGNORED_SIGNAL_WAIT and, when available, check the exact disposition."""
    status = Path(f"/proc/{process.pid}/status")
    has_proc_status = status.exists()
    process.send_signal(sig)
    # A fixed wait is the only way to show that something does not happen.
    time.sleep(IGNORED_SIGNAL_WAIT)
    require(process.poll() is None, f"{signal.Signals(sig).name} ended the process")
    if has_proc_status:
        match = re.search(r"^SigIgn:\s*([0-9a-fA-F]+)$", status.read_text(), re.MULTILINE)
        require(match is not None, "process status has no SigIgn mask")
        require(int(match[1], 16) & (1 << (sig - 1)), f"{signal.Signals(sig).name} is not SIG_IGN")
    print(
        f"ignored signal: {signal.Signals(sig).name} wait={IGNORED_SIGNAL_WAIT} "
        f"proc_checked={int(has_proc_status)}"
    )


def normal_run(server, sig):
    """Check the normal signal path, including trace and saved navigation."""
    server.process.send_signal(sig)
    server.wait(0)
    traces = list(server.directory.glob("rtkrcv_*.trace"))
    require(bool(traces), "run did not create a trace")
    text = b"".join(path.read_bytes() for path in traces)
    require(f"sigshut: sig={sig}\n".encode() in text, "missing shutdown signal trace")
    navigation = (server.directory / "rtkrcv.nav").read_text()
    require(navigation.startswith("IONUTC,"), "missing saved navigation data")
    require("navigation data save error" not in server.output().decode(), "navigation save failed")


def run_case(args, sig):
    """Use RPC on an ephemeral port to prove readiness and post-signal activity."""
    options = ["--no-console", "--rpc-port", "0", "--rpc-no-auth", "-t", "3", "-s"]
    # Server owns and reaps the process on all paths; its only protocol peer is
    # the existing standard-library WebSocket helper.
    with Server(args, options=options, token=None) as server:
        ws = server.connect()

        def running():
            reply = ws.request("getStatus")
            require("result" in reply, "status request failed")
            return reply["result"]["status"]["lifecycle"]["state"] == "running"

        wait_for(running, "running pipeline")
        if sig in (signal.SIGHUP, signal.SIGPIPE):
            ignored_signal(server.process, sig)
            require(running(), "ignored signal stopped run")
            require(server.process.poll() is None, "ignored signal killed run")
            normal_run(server, signal.SIGTERM)
        elif sig == signal.SIGSEGV:
            server.process.send_signal(sig)
            server.wait(-signal.SIGSEGV)
            require(b"*** SIGSEGV ***" in server.output(), "crash handler marker missing")
        else:
            normal_run(server, sig)


@contextmanager
def stream_process(args, command):
    """Own pipes, captures, isolated files and the child, even on assertion failure."""
    with tempfile.TemporaryDirectory(prefix="mrtk_signal_") as temp:
        directory = Path(temp)
        with (directory / "stderr").open("w+b") as stderr:
            process = subprocess.Popen(
                [str(args.mrtk), *command],
                cwd=directory,
                stdin=subprocess.PIPE,
                stdout=subprocess.DEVNULL,
                stderr=stderr,
                start_new_session=True,
                preexec_fn=child_limits,
            )
            try:
                yield process, directory
            except BaseException:
                print((directory / "stderr").read_text(errors="replace"), file=sys.stderr)
                raise
            finally:
                if process.poll() is None:
                    process.kill()
                process.wait(timeout=10)
                process.stdin.close()


def output(directory):
    """Read independently of the child's file offset."""
    return (directory / "stderr").read_bytes()


def alive_until(process, predicate, description):
    """Never mistake an early exit for readiness or successful I/O."""

    def check():
        require(process.poll() is None, f"process exited while waiting for {description}")
        return predicate()

    return wait_for(check, description)


def relay_case(args, sig):
    """Pass real bytes through stdin and verify flushing across normal shutdown."""
    command = ["relay", "-in", "file://", "-out", "file://output.bin", "-d", "10"]
    with stream_process(args, command) as (process, directory):
        alive_until(
            process,
            lambda: re.search(rb"\[[^\]]+\].* B .* bps", output(directory)),
            "relay status after handlers and loop initialization",
        )
        process.stdin.write(b"before signal\r\n")
        process.stdin.flush()
        target = directory / "output.bin"
        alive_until(process, lambda: target.read_bytes() == b"before signal\r\n", "relay output")
        if sig in (signal.SIGHUP, signal.SIGPIPE):
            ignored_signal(process, sig)
            process.stdin.write(b"after signal\n")
            process.stdin.flush()
            alive_until(
                process,
                lambda: target.read_bytes() == b"before signal\r\nafter signal\n",
                "relay output after ignored signal",
            )
            sig = signal.SIGTERM
        process.send_signal(sig)
        expected = -sig if sig == signal.SIGUSR2 else 0
        require(process.wait(timeout=10) == expected, f"relay exit was not {expected}")
        if expected == 0:
            require(b"stream server stop\n" in output(directory), "relay stop message missing")
            expected_data = b"before signal\r\n"
            if args.signal in ("SIGHUP", "SIGPIPE"):
                expected_data += b"after signal\n"
            require(target.read_bytes() == expected_data, "relay did not flush output")
        else:
            # pinned current behaviour (kept, each command keeps its signal set):
            # relay has no SIGUSR2 handler.
            require(b"stream server stop\n" not in output(directory), "unexpected normal shutdown")


def cssr_case(args, sig):
    """SBF mode accepts an idle stdin pipe without NAV, network or real data."""
    command = ["cssr2rtcm3", "-in", "sbf://file://", "-out", "file://output.rtcm3"]
    with stream_process(args, command) as (process, directory):
        alive_until(
            process, lambda: b"Running (Ctrl-C to stop)...\n" in output(directory), "CSSR ready"
        )
        if sig == signal.SIGPIPE:
            ignored_signal(process, sig)
            require(process.poll() is None, "SIGPIPE killed CSSR")
            sig = signal.SIGTERM
        process.send_signal(sig)
        # pinned current behaviour (kept, each command keeps its signal set):
        # CSSR has no SIGHUP or SIGUSR2 handler.
        expected = -sig if sig in (signal.SIGHUP, signal.SIGUSR2) else 0
        require(process.wait(timeout=10) == expected, f"CSSR exit was not {expected}")
        if expected == 0:
            require(b"Shutting down...\n" in output(directory), "CSSR shutdown message missing")
            require(
                b"Total: 0 epochs, 0 satellite-observations\n" in output(directory),
                "CSSR summary missing",
            )
            require((directory / "output.rtcm3").read_bytes() == b"", "idle CSSR produced output")
        else:
            require(b"Shutting down...\n" not in output(directory), "unexpected normal shutdown")


def main():
    """Run one independently registered command/signal case."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mrtk", type=Path, required=True)
    parser.add_argument("command", choices=("run", "relay", "cssr2rtcm3"))
    parser.add_argument(
        "signal", choices=("SIGINT", "SIGTERM", "SIGUSR2", "SIGHUP", "SIGPIPE", "SIGSEGV")
    )
    args = parser.parse_args()
    args.mrtk = args.mrtk.resolve()
    # Server's existing launcher inherits this limit, and all child exits are
    # verified using subprocess's negative POSIX signal return codes.
    child_limits()
    sig = getattr(signal, args.signal)
    start = time.monotonic()
    {"run": run_case, "relay": relay_case, "cssr2rtcm3": cssr_case}[args.command](args, sig)
    print(f"PASS {args.command} {args.signal} ({time.monotonic() - start:.2f}s)")


if __name__ == "__main__":
    main()

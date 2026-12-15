"""Exercise the optional model boundary offline, including malformed replies."""
import json
from pathlib import Path
import sys
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import intent


def check():
    with patch.object(intent, "HTTPConnection") as connection:
        assert intent.translate("  Take A   Snapshot!", "model") == "snapshot"
        assert intent.translate("unsupported") == "reject"
        connection.assert_not_called()
        server = connection.return_value
        reply = server.getresponse.return_value
        reply.status = 200
        for body, expected in [
            (json.dumps({"response": '"memory"'}).encode(), "memory"),
            (json.dumps({"response": '"memory" "run"'}).encode(), "reject"),
            (b'{"response":" increment "}', "increment"),
            (b'{"response":"fault disk"}', "reject"),
            (b'{"response":"memory\\nrun"}', "reject"),
            (b'{"response":"yes"}', "reject"),
            (b'{"response":[]}', "reject"),
            (b'[]', "reject"), (b'{', "reject"), (b' ' * 65537, "reject")
        ]:
            reply.read.return_value = body
            assert intent.translate("do something", "model") == expected
        connection.assert_called_with("127.0.0.1", 11434, timeout=45)
        request = server.request.call_args.args
        assert request[:2] == ("POST", "/api/generate")
        assert json.loads(request[2])["model"] == "model"
        reply.status = 302
        assert intent.translate("follow redirect", "model") == "reject"
        server.request.side_effect = TimeoutError
        assert intent.translate("missing host", "model") == "reject"
        server.close.assert_called()
    print("PASS intent allowlist, model response validation and offline fallback")


if __name__ == "__main__":
    check()

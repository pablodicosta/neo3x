# SPDX-License-Identifier: GPL-2.0-or-later
import unittest

import refvm_mcp


class Protocol(unittest.TestCase):
    def test_initialize_echoes_the_version(self):
        reply = refvm_mcp.handle({"jsonrpc": "2.0", "id": 1, "method": "initialize",
                                  "params": {"protocolVersion": "2025-06-18"}})
        self.assertEqual(reply["result"]["protocolVersion"], "2025-06-18")
        self.assertIn("tools", reply["result"]["capabilities"])

    def test_notifications_get_no_reply(self):
        self.assertIsNone(refvm_mcp.handle({"jsonrpc": "2.0", "method": "notifications/initialized"}))

    def test_every_tool_has_a_schema(self):
        tools = refvm_mcp.handle({"jsonrpc": "2.0", "id": 2, "method": "tools/list"})["result"]["tools"]
        self.assertIn("wait_for_text", [t["name"] for t in tools])
        for tool in tools:
            self.assertEqual(tool["inputSchema"]["type"], "object")

    def test_argv_of_a_call(self):
        build = refvm_mcp.TOOLS["press_keys"][2]
        self.assertEqual(build({"keys": "alt-f r"}), ["keys", "alt-f r"])

    def test_launch_of_a_machine(self):
        build = refvm_mcp.TOOLS["launch"][2]
        self.assertEqual(build({"machine": "m"}), ["launch", "--machine", "m"])
        self.assertEqual(build({"disk": "d.img", "fresh": True}), ["launch", "--disk", "d.img", "--fresh"])

    def test_unknown_tool(self):
        reply = refvm_mcp.handle({"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {"name": "nope"}})
        self.assertEqual(reply["error"]["code"], -32602)


if __name__ == "__main__":
    unittest.main()

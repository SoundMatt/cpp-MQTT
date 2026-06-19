// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once
// fusa:req REQ-MQTT-064 REQ-MQTT-066 REQ-MQTT-067

#include <istream>
#include <ostream>

namespace cppmqtt::cli {

// run_connect implements RELAY spec §11.2 connect:
//   connect <endpoint> [--timeout duration]
// Dials the MQTT broker and reports success or failure.
// Exit: 0 connected, 1 failed, 2 invalid args.
int run_connect(int argc, char* argv[], std::ostream& out, std::ostream& err);

// run_send implements RELAY spec §11.2 send in two forms:
//   send --topic T --payload P [--qos 0|1|2] [--endpoint addr]  (single message)
//   send --format json [--endpoint addr]                          (NDJSON streaming sink)
// Exit: 0 sent, 1 error, 2 invalid args.
int run_send(std::istream& in, std::ostream& out, std::ostream& err,
             int argc, char* argv[]);

// run_subscribe implements RELAY spec §11.2 subscribe:
//   subscribe [--topic FILTER] [--format json] [--count N] [--qos 0|1|2] [--endpoint addr]
// Subscribes and prints received messages as relay::Message NDJSON on stdout.
// --count N exits after N messages; omitting it runs until SIGINT.
// Exit: 0 clean, 1 error, 2 invalid args.
int run_subscribe(std::ostream& out, std::ostream& err, int argc, char* argv[]);

} // namespace cppmqtt::cli

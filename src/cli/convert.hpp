// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once
// fusa:req REQ-MQTT-065

#include <istream>
#include <ostream>

namespace cppmqtt::cli {

// run_convert implements RELAY spec §11.2 convert:
//   convert --protocol MQTT [--format json]
//
// Reads one canonical mqtt::Message value as JSON on stdin, runs it through
// to_relay_message() (the same code path used at runtime), and writes the
// resulting relay::Message as JSON on stdout with a zeroed timestamp so the
// result is byte-comparable across implementations.
//
// Exit codes: 0 converted, 1 invalid input, 2 invalid args.
int run_convert(std::istream& in, std::ostream& out, std::ostream& err,
                int argc, char* argv[]);

} // namespace cppmqtt::cli

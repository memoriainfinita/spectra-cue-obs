// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <nlohmann/json.hpp>
#include <spectra/show.h>
#include <spectra_host/inbound_message.h>

namespace spectra::host {

struct BridgeContext;   // bridge_commands.h

// True if a binding source matches an incoming source (midi: channel+number;
// osc: address; kind must be equal).
bool source_matches(const spectra::TriggerSource& binding, const spectra::TriggerSource& incoming);

// Translate an action into an apply_command body ({"cmd":...} plus params).
nlohmann::json action_to_command(const spectra::TriggerAction& action);

// Match `msg` against ctx.engine.show().triggers and run every enabled match.
// Learn captures instead of dispatching; CC fires on a rising cross of 64;
// a network-origin `command` obeys command_needs_loopback.
void dispatch_trigger(BridgeContext& ctx, const InboundMessage& msg);

}  // namespace spectra::host

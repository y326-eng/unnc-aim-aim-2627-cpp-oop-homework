#include "dispatch/scheduler.hpp"

#include <cctype>
#include <stdexcept>
#include <string>
#include <utility>

namespace dispatch {
namespace {

bool has_surrounding_whitespace(const std::string& value) {
    if (value.empty()) {
        return true;
    }
    const unsigned char first = static_cast<unsigned char>(value.front());
    const unsigned char last = static_cast<unsigned char>(value.back());
    return std::isspace(first) != 0 || std::isspace(last) != 0;
}

bool valid_identifier(const std::string& value) {
    return !has_surrounding_whitespace(value);
}

bool valid_order(const warehouse::Order& order) {
    return valid_identifier(order.id) && valid_identifier(order.sku) &&
           order.quantity > 0;
}

}  // namespace

Scheduler::Scheduler(warehouse::Inventory& inventory,
                     std::unique_ptr<DispatchPolicy> policy,
                     audit::Trace& trace)
    : inventory_(inventory), policy_(std::move(policy)), trace_(trace) {
    if (!policy_) {
        throw std::invalid_argument("dispatch policy cannot be null");
    }
}

DispatchDecision Scheduler::submit(const warehouse::Order& order) {
    if (!valid_order(order)) {
        return {false, order.id, std::string{},
                "invalid order: identifiers must be non-empty without "
                "surrounding whitespace and quantity must be positive"};
    }

    const auto candidates = inventory_.available_for(order);
    if (candidates.empty()) {
        return {false, order.id, std::string{}, "no available station"};
    }

    const auto selected = policy_->select(order, candidates);
    if (!selected.has_value()) {
        return {false, order.id, std::string{},
                "dispatch policy selected no station"};
    }

    if (!inventory_.reserve(order, *selected)) {
        return {false, order.id, std::string{},
                "failed to reserve station " + *selected};
    }

    trace_.append("DISPATCH " + order.id + " " + *selected);
    return {true, order.id, *selected, "accepted"};
}

std::vector<DispatchDecision> Scheduler::submit_all(
    const std::vector<warehouse::Order>& orders) {
    std::vector<DispatchDecision> decisions;
    decisions.reserve(orders.size());
    for (const auto& order : orders) {
        decisions.push_back(submit(order));
    }
    return decisions;
}

bool Scheduler::complete(const std::string& station_id,
                         const std::string& order_id,
                         std::string& failure_reason) {
    failure_reason.clear();
    const auto current = inventory_.station(station_id);
    if (!current.has_value()) {
        failure_reason = "station not found: " + station_id;
        return false;
    }
    if (current->robot_state != warehouse::RobotState::busy) {
        failure_reason = "station is idle: " + station_id;
        return false;
    }
    if (current->current_order_id != order_id) {
        failure_reason = "order mismatch at station " + station_id;
        return false;
    }
    if (!inventory_.finish(station_id, order_id)) {
        failure_reason = "failed to finish order at station " + station_id;
        return false;
    }
    trace_.append("COMPLETE " + order_id + " " + station_id);
    return true;
}

const warehouse::Inventory& Scheduler::inventory() const { return inventory_; }

const audit::Trace& Scheduler::trace() const { return trace_; }

}  // namespace dispatch

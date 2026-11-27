#include "warehouse/domain.hpp"

#include <cctype>
#include <stdexcept>
#include <string>

namespace warehouse {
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

bool valid_order(const Order& order) {
    return valid_identifier(order.id) && valid_identifier(order.sku) &&
           order.quantity > 0;
}

}  // namespace

void Inventory::add_station(const std::string& station_id, int stock) {
    if (!valid_identifier(station_id)) {
        throw std::invalid_argument(
            "station id must be non-empty without surrounding whitespace");
    }
    if (stock < 0) {
        throw std::invalid_argument("station stock must be non-negative");
    }
    if (stations_.find(station_id) != stations_.end()) {
        throw std::invalid_argument("duplicate station id: " + station_id);
    }
    stations_.emplace(
        station_id,
        PickStation{station_id, stock, RobotState::idle, std::string{}});
}

std::optional<PickStation> Inventory::station(
    const std::string& station_id) const {
    const auto found = stations_.find(station_id);
    if (found == stations_.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::vector<PickStation> Inventory::stations() const {
    std::vector<PickStation> result;
    result.reserve(stations_.size());
    for (const auto& item : stations_) {
        result.push_back(item.second);
    }
    return result;
}

std::vector<PickStation> Inventory::available_for(const Order& order) const {
    std::vector<PickStation> candidates;
    if (!valid_order(order)) {
        return candidates;
    }
    // std::map keeps stations ordered by station id lexicographically.
    for (const auto& item : stations_) {
        const PickStation& station = item.second;
        if (station.robot_state == RobotState::idle &&
            station.stock >= order.quantity) {
            candidates.push_back(station);
        }
    }
    return candidates;
}

bool Inventory::reserve(const Order& order, const std::string& station_id) {
    if (!valid_order(order) || !valid_identifier(station_id)) {
        return false;
    }
    const auto found = stations_.find(station_id);
    if (found == stations_.end()) {
        return false;
    }
    PickStation& station = found->second;
    if (station.robot_state != RobotState::idle ||
        station.stock < order.quantity) {
        return false;
    }
    station.stock -= order.quantity;
    station.robot_state = RobotState::busy;
    station.current_order_id = order.id;
    return true;
}

bool Inventory::finish(const std::string& station_id,
                       const std::string& order_id) {
    if (!valid_identifier(station_id) || !valid_identifier(order_id)) {
        return false;
    }
    const auto found = stations_.find(station_id);
    if (found == stations_.end()) {
        return false;
    }
    PickStation& station = found->second;
    if (station.robot_state != RobotState::busy ||
        station.current_order_id != order_id) {
        return false;
    }
    station.robot_state = RobotState::idle;
    station.current_order_id.clear();
    return true;
}

}  // namespace warehouse

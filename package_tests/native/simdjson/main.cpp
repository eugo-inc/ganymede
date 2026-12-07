/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for simdjson: core API; calls padded_string(), get_active_implementation().
 */

#include <simdjson.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

int main() {
    using namespace simdjson;

    ondemand::parser on_demand_parser;
    padded_string json = padded_string(std::string(R"({"a": [1, 2, 3], "b": "text"})"));
    ondemand::document document = on_demand_parser.iterate(json);
    int64_t sum = 0;
    for (auto value : document["a"].get_array()) {
        int64_t number = 0;
        if (value.get_int64().get(number) != SUCCESS) {
            return 2;
        }
        sum += number;
    }
    if (sum != 6) {
        return 3;
    }

    dom::parser dom_parser;
    dom::element element;
    if (dom_parser.parse(padded_string(std::string(R"({"a": garbage)"))).get(element) == SUCCESS) {
        return 4;
    }

    const std::string_view implementation_name = get_active_implementation()->name();
#if defined(__aarch64__)
    if (implementation_name != "arm64") {
        std::printf("expected the arm64 code path, got %.*s\n", static_cast<int>(implementation_name.size()),
                    implementation_name.data());
        return 5;
    }
#endif
    std::printf("simdjson %s sum=%lld implementation=%.*s\n", SIMDJSON_VERSION, static_cast<long long>(sum),
                static_cast<int>(implementation_name.size()), implementation_name.data());
    return 0;
}

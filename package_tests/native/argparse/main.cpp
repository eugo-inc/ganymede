/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for argparse: core API; compiles against <argparse/argparse.hpp>, <exception>.
 */

#include <argparse/argparse.hpp>

#include <cstdio>
#include <exception>
#include <string>
#include <vector>

static void add_arguments(argparse::ArgumentParser &parser) {
    parser.add_argument("input");
    parser.add_argument("output");
    parser.add_argument("-y", "--yuv").choices("444", "422", "420", "400");
    parser.add_argument("-q", "--qcolor").scan<'d', int>().default_value(60).nargs(1);
    parser.add_argument("--ignore-alpha").flag();
}

int main() {
    argparse::ArgumentParser parser("demo_argparse_test", "", argparse::default_arguments::help);
    add_arguments(parser);
    parser.parse_args(std::vector<std::string>{"test", "-q", "42", "in.png", "--ignore-alpha", "out.avif"});
    if (parser.get<std::string>("input") != "in.png" || parser.get<std::string>("output") != "out.avif" ||
        parser.get<int>("--qcolor") != 42 || !parser.get<bool>("--ignore-alpha") || parser.is_used("--yuv") ||
        parser.present<std::string>("--yuv").has_value()) {
        std::fprintf(stderr, "ARGPARSE-CHECK: FAIL: the command line was not read as written\n");
        return 1;
    }
    try {
        argparse::ArgumentParser refusing("demo_argparse_test", "", argparse::default_arguments::help);
        add_arguments(refusing);
        refusing.parse_args(std::vector<std::string>{"test", "--yuv", "421", "in.png", "out.avif"});
    } catch (const std::exception &refusal) {
        std::printf("ARGPARSE-CHECK: ok; a wrong word is refused: %s\n", refusal.what());
        return 0;
    }
    std::fprintf(stderr, "ARGPARSE-CHECK: FAIL: --yuv 421 was accepted\n");
    return 1;
}

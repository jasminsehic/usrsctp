/*
 * Copyright (c) 2026
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include <rtc/rtc.hpp>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <future>
#include <iostream>
#include <memory>
#include <thread>

using namespace std::chrono_literals;

static bool run_iteration(unsigned int iteration) {
    rtc::Configuration config1;
    config1.disableAutoNegotiation = true;
    rtc::PeerConnection pc1(config1);

    rtc::Configuration config2;
    config2.disableAutoNegotiation = true;
    rtc::PeerConnection pc2(config2);

    pc1.onLocalDescription([&pc2](rtc::Description description) {
        pc2.setRemoteDescription(std::string(description));
        pc2.setLocalDescription();
    });
    pc1.onLocalCandidate([&pc2](rtc::Candidate candidate) {
        pc2.addRemoteCandidate(std::string(candidate));
    });
    pc2.onLocalDescription([&pc1](rtc::Description description) {
        pc1.setRemoteDescription(std::string(description));
    });
    pc2.onLocalCandidate([&pc1](rtc::Candidate candidate) {
        pc1.addRemoteCandidate(std::string(candidate));
    });

    auto channel1 = pc1.createDataChannel("issue-771");
    pc1.setLocalDescription();

    const auto deadline = std::chrono::steady_clock::now() + 15s;
    while (std::chrono::steady_clock::now() < deadline) {
        if (pc1.state() == rtc::PeerConnection::State::Connected &&
            pc2.state() == rtc::PeerConnection::State::Connected &&
            channel1->isOpen()) {
            break;
        }
        std::this_thread::sleep_for(10ms);
    }

    if (pc1.state() != rtc::PeerConnection::State::Connected ||
        pc2.state() != rtc::PeerConnection::State::Connected ||
        !channel1->isOpen()) {
        std::cerr << "Iteration " << iteration << ": data channel did not open\n";
        return false;
    }

    // Exercise libdatachannel's real SctpTransport::close(), processor queue,
    // upcall/write callbacks, InstancesSet protection and destructor ordering.
    std::thread close1([&pc1] { pc1.close(); });
    std::thread close2([&pc2] { pc2.close(); });
    close1.join();
    close2.join();

    // Destroy both PeerConnections before the next iteration. Their SCTP
    // transport destructors perform usrsctp_close() and address deregistration.
    return true;
}

int main(int argc, char **argv) {
    unsigned int iterations = 100;
    if (argc > 1) {
        char *end = nullptr;
        unsigned long value = std::strtoul(argv[1], &end, 10);
        if (*argv[1] == '\0' || *end != '\0' || value == 0 || value > 10000) {
            std::cerr << "Usage: issue-771-reproducer [iterations: 1..10000]\n";
            return 2;
        }
        iterations = static_cast<unsigned int>(value);
    }

    rtc::InitLogger(rtc::LogLevel::Warning);
    for (unsigned int i = 0; i < iterations; ++i) {
        if (!run_iteration(i)) {
            return 1;
        }
    }

    if (rtc::Cleanup().wait_for(30s) == std::future_status::timeout) {
        std::cerr << "libdatachannel cleanup timed out\n";
        return 1;
    }

    std::cout << iterations << " libdatachannel lifecycle iterations completed\n";
    return 0;
}

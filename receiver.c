#include <iostream>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <chrono>
#include <thread>
#include <map>
#include <mutex>

#pragma pack(push, 1)
struct CompactPacket {
    uint32_t seq;
    char payload[160];
    char prev_payload[120];
};
#pragma pack(pop)

std::map<uint32_t, std::string> jitter_buffer;
std::mutex buffer_mutex;

void network_receive_loop(int rx_fd) {
    CompactPacket packet;
    while (true) {
        ssize_t received = recvfrom(rx_fd, &packet, sizeof(packet), 0, nullptr, nullptr);
        if (received < (ssize_t)sizeof(CompactPacket)) continue;

        std::lock_guard<std::mutex> lock(buffer_mutex);

        uint32_t current_seq = packet.seq;
        
        if (jitter_buffer.find(current_seq) == jitter_buffer.end()) {
            jitter_buffer[current_seq] = std::string(packet.payload, 160);
        }

        if (current_seq > 0) {
            uint32_t prev_seq = current_seq - 1;
            if (jitter_buffer.find(prev_seq) == jitter_buffer.end()) {
                char reconstructed[160];
                std::memcpy(reconstructed, packet.prev_payload, 120);
                std::memset(reconstructed + 120, 0, 40); // Pad with zeros
                jitter_buffer[prev_seq] = std::string(reconstructed, 160);
            }
        }
    }
}

int main() {
    // Parse absolute start time from the python harness
    const char* t0_env = std::getenv("T0");
    const char* delay_env = std::getenv("DELAY_MS");

    double t0 = t0_env ? std::stod(t0_env) : 0.0;
    long long delay_ms = delay_env ? std::stoll(delay_env) : 45;

    int rx_fd = socket(AF_INET, SOCK_DGRAM, 0);
    int tx_fd = socket(AF_INET, SOCK_DGRAM, 0);

    // Make TX socket non-blocking so the kernel network stack doesn't stall our timer
    int flags = fcntl(tx_fd, F_GETFL, 0);
    fcntl(tx_fd, F_SETFL, flags | O_NONBLOCK);

    sockaddr_in addr_rx{}, addr_tx{};
    addr_rx.sin_family = AF_INET;
    addr_rx.sin_port = htons(47002);
    addr_rx.sin_addr.s_addr = inet_addr("127.0.0.1");

    addr_tx.sin_family = AF_INET;
    addr_tx.sin_port = htons(47020);
    addr_tx.sin_addr.s_addr = inet_addr("127.0.0.1");

    if (bind(rx_fd, (struct sockaddr*)&addr_rx, sizeof(addr_rx)) < 0) {
        std::cerr << "Receiver failed to bind to 47002\n";
        return 1;
    }

    std::thread receive_thread(network_receive_loop, rx_fd);
    receive_thread.detach();

    // Map Python's strict T0 host epoch into a C++ microsecond timeline
    long long t0_micros = static_cast<long long>(t0 * 1000000.0);
    auto playout_start = std::chrono::system_clock::time_point(std::chrono::microseconds(t0_micros)) 
                         + std::chrono::milliseconds(delay_ms);

    uint32_t current_play_seq = 0;
    char tx_buffer[164];

    while (true) {
        auto deadline = playout_start + std::chrono::milliseconds(current_play_seq * 20);
        
        // HYBRID SLEEP: Eliminates OS scheduler overshoot jitter
        while (true) {
            auto now = std::chrono::system_clock::now();
            if (now >= deadline) break;
            
            auto diff_us = std::chrono::duration_cast<std::chrono::microseconds>(deadline - now).count();
            if (diff_us > 2000) {
                // Yield CPU if we have more than 2ms remaining
                std::this_thread::sleep_for(std::chrono::microseconds(500));
            }
            // Otherwise, tight spin-loop for the last <2ms for perfect microsecond release precision
        }

        std::string payload_to_send;
        {
            std::lock_guard<std::mutex> lock(buffer_mutex);
            auto it = jitter_buffer.find(current_play_seq);
            if (it != jitter_buffer.end()) {
                payload_to_send = it->second;
            }
        }

        std::memset(tx_buffer, 0, 164); // Completely zero out memory baseline
        uint32_t net_seq = htonl(current_play_seq);
        std::memcpy(tx_buffer, &net_seq, 4);

        if (!payload_to_send.empty()) {
            std::memcpy(tx_buffer + 4, payload_to_send.data(), 160);
        }

        // Fire instantly with MSG_DONTWAIT
        sendto(tx_fd, tx_buffer, 164, MSG_DONTWAIT, (struct sockaddr*)&addr_tx, sizeof(addr_tx));
        
        if (current_play_seq % 100 == 0) {
            std::lock_guard<std::mutex> lock(buffer_mutex);
            jitter_buffer.erase(jitter_buffer.begin(), jitter_buffer.lower_bound(current_play_seq - 50));
        }

        current_play_seq++;
    }

    close(rx_fd);
    close(tx_fd);
    return 0;
}
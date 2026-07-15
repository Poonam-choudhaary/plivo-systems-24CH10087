#include <iostream>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>

#pragma pack(push, 1)
struct CompactPacket {
    uint32_t seq;
    char payload[160];
    char prev_payload[120]; // Truncated previous payload to save bandwidth
}; // 284 bytes (Wire size: 312 bytes. Overhead: ~1.62x)
#pragma pack(pop)

int main() {
    int in_fd = socket(AF_INET, SOCK_DGRAM, 0);
    int out_fd = socket(AF_INET, SOCK_DGRAM, 0);

    sockaddr_in addr_in{}, addr_out{};
    addr_in.sin_family = AF_INET;
    addr_in.sin_port = htons(47010);
    addr_in.sin_addr.s_addr = inet_addr("127.0.0.1");

    addr_out.sin_family = AF_INET;
    addr_out.sin_port = htons(47001);
    addr_out.sin_addr.s_addr = inet_addr("127.0.0.1");

    if (bind(in_fd, (struct sockaddr*)&addr_in, sizeof(addr_in)) < 0) {
        std::cerr << "Sender failed to bind to 47010\n";
        return 1;
    }

    char rx_buffer[164];
    char last_payload[160];
    std::memset(last_payload, 0, 160);

    while (true) {
        ssize_t received = recvfrom(in_fd, rx_buffer, sizeof(rx_buffer), 0, nullptr, nullptr);
        if (received < 164) continue;

        uint32_t seq;
        std::memcpy(&seq, rx_buffer, 4);
        seq = ntohl(seq);

        CompactPacket packet{};
        packet.seq = seq;
        std::memcpy(packet.payload, rx_buffer + 4, 160);
        std::memcpy(packet.prev_payload, last_payload, 120); // Copy first 120 bytes of previous

        sendto(out_fd, &packet, sizeof(packet), 0, (struct sockaddr*)&addr_out, sizeof(addr_out));

        std::memcpy(last_payload, rx_buffer + 4, 160);
    }

    close(in_fd);
    close(out_fd);
    return 0;
}
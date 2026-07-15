/*
 * SENDER IMPLEMENTATION
 * 
 * Chosen FEC Strategy: Group-based XOR parity.
 * k = 4 (1 parity packet for every 4 data packets).
 *
 * Why FEC over retransmission?
 * Retransmissions require a NACK to cross the hostile relay back to the sender, 
 * and then the retransmitted packet to cross the hostile relay again. This 
 * costs at least 1 RTT (round-trip time), which often violates strict real-time
 * playout deadlines under high jitter/delay. FEC avoids this latency penalty
 * entirely by proactively sending redundant data, allowing zero-RTT recovery.
 *
 * Known failure mode:
 * This group XOR strategy can only recover from a single packet loss within a 
 * group of k frames. If 2 or more packets are lost in the same group (burst loss),
 * the missing frames cannot be reconstructed and will be missed.
 */
#include <iostream>
#include <vector>
#include <cstring>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>

const int K = 4;
const int PAYLOAD_SIZE = 160;

#pragma pack(push, 1)
struct DataPacket {
    uint8_t type; // 0
    uint32_t seq; // Big-endian
    uint8_t payload[PAYLOAD_SIZE];
};

struct ParityPacket {
    uint8_t type; // 1
    uint32_t group_start_seq; // Big-endian
    uint8_t k;
    uint8_t parity_payload[PAYLOAD_SIZE];
};
#pragma pack(pop)

int main() {
    int in_fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in in_addr = {};
    in_addr.sin_family = AF_INET;
    in_addr.sin_port = htons(47010);
    in_addr.sin_addr.s_addr = inet_addr("127.0.0.1");
    if (bind(in_fd, (struct sockaddr*)&in_addr, sizeof(in_addr)) < 0) {
        perror("bind 47010");
        return 1;
    }

    int out_fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in relay_addr = {};
    relay_addr.sin_family = AF_INET;
    relay_addr.sin_port = htons(47001);
    relay_addr.sin_addr.s_addr = inet_addr("127.0.0.1");

    uint8_t current_xor[PAYLOAD_SIZE] = {0};
    uint32_t current_group_start = 0;
    bool group_active = false;

    uint8_t recv_buf[2048];

    while (true) {
        ssize_t n = recvfrom(in_fd, recv_buf, sizeof(recv_buf), 0, nullptr, nullptr);
        if (n != 4 + PAYLOAD_SIZE) continue;

        // Extract seq (in big-endian)
        uint32_t seq_be;
        memcpy(&seq_be, recv_buf, 4);
        uint32_t seq = ntohl(seq_be);

        // Prepare and send data packet
        DataPacket data_pkt;
        data_pkt.type = 0;
        data_pkt.seq = seq_be;
        memcpy(data_pkt.payload, recv_buf + 4, PAYLOAD_SIZE);
        
        sendto(out_fd, &data_pkt, sizeof(data_pkt), 0, (struct sockaddr*)&relay_addr, sizeof(relay_addr));

        uint32_t group_start = seq - (seq % K);

        if (!group_active || current_group_start != group_start) {
            memset(current_xor, 0, PAYLOAD_SIZE);
            current_group_start = group_start;
            group_active = true;
        }

        for (int i = 0; i < PAYLOAD_SIZE; ++i) {
            current_xor[i] ^= data_pkt.payload[i];
        }

        // If this frame completes the group, send parity packet
        if ((seq + 1) % K == 0) {
            ParityPacket parity_pkt;
            parity_pkt.type = 1;
            parity_pkt.group_start_seq = htonl(current_group_start);
            parity_pkt.k = K;
            memcpy(parity_pkt.parity_payload, current_xor, PAYLOAD_SIZE);
            
            sendto(out_fd, &parity_pkt, sizeof(parity_pkt), 0, (struct sockaddr*)&relay_addr, sizeof(relay_addr));
            group_active = false;
        }
    }

    return 0;
}

#include <iostream>
#include <vector>
#include <cstring>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <thread>
#include <chrono>
#include <atomic>

const int K = 2;
const int D = 2; // Interleave depth
const int PAYLOAD_SIZE = 160;
// 1024 slots provide >20 seconds of jitter buffer at 20ms per frame.
// This is exceptionally safe and avoids wrap-around while reading.
const int BUFFER_SIZE = 1024; 
const int MAX_GROUPS = 1024;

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
    uint8_t d; // Interleave depth
    uint8_t parity_payload[PAYLOAD_SIZE];
};
#pragma pack(pop)

struct FrameSlot {
    uint32_t seq;
    uint8_t payload[PAYLOAD_SIZE];
    std::atomic<bool> ready{false};
    uint32_t max_seq{0};
    bool initialized{false};
};

std::atomic<uint32_t> current_playout_seq{0};

struct GroupState {
    uint32_t start_seq;
    bool has_parity;
    uint8_t parity_payload[PAYLOAD_SIZE];
};

FrameSlot circular_buffer[BUFFER_SIZE];
GroupState groups[MAX_GROUPS];

void try_recover_group(uint32_t group_start) {
    uint32_t g_idx = group_start % MAX_GROUPS;
    if (groups[g_idx].start_seq != group_start || !groups[g_idx].has_parity) {
        return;
    }
    
    int missing_count = 0;
    uint32_t missing_seq = 0;
    
    for (uint32_t i = 0; i < K; ++i) {
        uint32_t seq = group_start + i * D; // Stride by D
        uint32_t idx = seq % BUFFER_SIZE;
        if (!circular_buffer[idx].ready.load(std::memory_order_acquire) || circular_buffer[idx].seq != seq) {
            missing_count++;
            missing_seq = seq;
        }
    }
    
    if (missing_count == 1) {
        uint32_t missing_idx = missing_seq % BUFFER_SIZE;
        uint8_t recovered[PAYLOAD_SIZE];
        memcpy(recovered, groups[g_idx].parity_payload, PAYLOAD_SIZE);
        
        for (uint32_t i = 0; i < K; ++i) {
            uint32_t seq = group_start + i * D; // Stride by D
            if (seq != missing_seq) {
                uint32_t idx = seq % BUFFER_SIZE;
                for (int j = 0; j < PAYLOAD_SIZE; ++j) {
                    recovered[j] ^= circular_buffer[idx].payload[j];
                }
            }
        }
        
        if (!circular_buffer[missing_idx].initialized || missing_seq > circular_buffer[missing_idx].max_seq) {
            circular_buffer[missing_idx].initialized = true;
            circular_buffer[missing_idx].max_seq = missing_seq;
            circular_buffer[missing_idx].ready.store(false, std::memory_order_relaxed);
            circular_buffer[missing_idx].seq = missing_seq;
            memcpy(circular_buffer[missing_idx].payload, recovered, PAYLOAD_SIZE);
            circular_buffer[missing_idx].ready.store(true, std::memory_order_release);
        }
    }
}

void network_thread_func(int in_fd) {
    struct pollfd pfd;
    pfd.fd = in_fd;
    pfd.events = POLLIN;

    uint8_t recv_buf[2048];

    while (true) {
        int ret = poll(&pfd, 1, 10);
        if (ret > 0) {
            ssize_t n = recvfrom(in_fd, recv_buf, sizeof(recv_buf), 0, nullptr, nullptr);
            if (n < 0) continue;
            
            if (n > 0) {
                uint8_t type = recv_buf[0];
                if (type == 0 && n == sizeof(DataPacket)) {
                    DataPacket data_pkt;
                    memcpy(&data_pkt, recv_buf, sizeof(DataPacket));
                    
                    uint32_t seq = ntohl(data_pkt.seq);
                    uint32_t playout_seq = current_playout_seq.load(std::memory_order_relaxed);
                    if (seq < playout_seq) {
                        std::cout << "[LATE DATA] seq " << seq << " arrived late (current playout is " << playout_seq << ")\n";
                    }
                    
                    uint32_t idx = seq % BUFFER_SIZE;
                    
                    if (circular_buffer[idx].initialized && seq <= circular_buffer[idx].max_seq) {
                        continue;
                    }
                    circular_buffer[idx].initialized = true;
                    circular_buffer[idx].max_seq = seq;
                    
                    circular_buffer[idx].ready.store(false, std::memory_order_relaxed);
                    circular_buffer[idx].seq = seq;
                    memcpy(circular_buffer[idx].payload, data_pkt.payload, PAYLOAD_SIZE);
                    circular_buffer[idx].ready.store(true, std::memory_order_release);
                    
                    try_recover_group(seq - (seq % (K * D)) + (seq % D));
                } else if (type == 1 && n == sizeof(ParityPacket)) {
                    ParityPacket parity_pkt;
                    memcpy(&parity_pkt, recv_buf, sizeof(ParityPacket));
                    
                    uint32_t group_start = ntohl(parity_pkt.group_start_seq);
                    uint32_t playout_seq = current_playout_seq.load(std::memory_order_relaxed);
                    if (group_start + (K-1)*D < playout_seq) {
                        std::cout << "[LATE PARITY] Parity for group " << group_start << " arrived late!\n";
                    }
                    
                    if (parity_pkt.k != K || parity_pkt.d != D) continue;
                    
                    uint32_t g_idx = group_start % MAX_GROUPS;
                    if (groups[g_idx].start_seq != group_start) {
                        groups[g_idx].start_seq = group_start;
                        groups[g_idx].has_parity = false;
                    }
                    groups[g_idx].has_parity = true;
                    memcpy(groups[g_idx].parity_payload, parity_pkt.parity_payload, PAYLOAD_SIZE);
                    
                    try_recover_group(group_start);
                }
            }
        }
    }
}

int main() {
    std::cout << "[RECEIVER] Starting with K=" << K << ", D=" << D << std::endl;
    const char* t0_env = getenv("T0");
    const char* duration_env = getenv("DURATION_S");
    const char* delay_env = getenv("DELAY_MS");
    if (!t0_env || !duration_env || !delay_env) {
        std::cerr << "Missing env vars!\n";
        return 1;
    }
    double t0 = std::stod(t0_env);
    if (t0 > 1e11) { // T0 is in ms
        t0 /= 1000.0;
    }
    double duration = std::stod(duration_env);
    double delay_ms = std::stod(delay_env);

    int in_fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in in_addr = {};
    in_addr.sin_family = AF_INET;
    in_addr.sin_port = htons(47002);
    in_addr.sin_addr.s_addr = inet_addr("127.0.0.1");
    if (bind(in_fd, (struct sockaddr*)&in_addr, sizeof(in_addr)) < 0) {
        perror("bind 47002");
        return 1;
    }

    int flags = fcntl(in_fd, F_GETFL, 0);
    fcntl(in_fd, F_SETFL, flags | O_NONBLOCK);

    std::thread net_thread(network_thread_func, in_fd);

    int out_fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in player_addr = {};
    player_addr.sin_family = AF_INET;
    player_addr.sin_port = htons(47020);
    player_addr.sin_addr.s_addr = inet_addr("127.0.0.1");

    double epsilon = 0.004; // 4ms buffer for playout thread processing

    for (uint32_t i = 0; ; ++i) {
        double target_sec = t0 + delay_ms / 1000.0 + i * 0.020 - epsilon;
        auto dur = std::chrono::duration<double>(target_sec);
        auto wake_time = std::chrono::system_clock::time_point(
            std::chrono::duration_cast<std::chrono::system_clock::duration>(dur)
        );

        std::this_thread::sleep_until(wake_time);
        
        current_playout_seq.store(i, std::memory_order_relaxed);

        uint32_t idx = i % BUFFER_SIZE;
        if (circular_buffer[idx].ready.load(std::memory_order_acquire) && circular_buffer[idx].seq == i) {
            uint8_t out_buf[4 + PAYLOAD_SIZE];
            uint32_t seq_be = htonl(i);
            memcpy(out_buf, &seq_be, 4);
            memcpy(out_buf + 4, circular_buffer[idx].payload, PAYLOAD_SIZE);

            sendto(out_fd, out_buf, sizeof(out_buf), 0, (struct sockaddr*)&player_addr, sizeof(player_addr));
        } else {
            std::cout << "[MISS] seq " << i << " missed playout deadline.\n";
        }
    }

    net_thread.join();
    return 0;
}

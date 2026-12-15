#ifndef DRONE_OFFLINE_DIAGNOSTICS_H
#define DRONE_OFFLINE_DIAGNOSTICS_H

#include <filesystem>
#include <string>

#include "records.h"

namespace offline {
/** @brief Own exactly one child diagnostic process and its private endpoint. */
class DiagnosticWorker {
public:
    DiagnosticWorker(std::filesystem::path executable, std::filesystem::path output, std::int64_t deadline_ns);
    ~DiagnosticWorker() noexcept;
    DiagnosticWorker(const DiagnosticWorker &) = delete;
    DiagnosticWorker &operator=(const DiagnosticWorker &) = delete;
    int stop(std::int64_t deadline_ns);
    bool alive() const;
    int pid() const noexcept { return pid_; }
    const std::string &socket() const noexcept { return socket_; }
private:
    int pid_{-1}, status_{-1};
    std::string socket_{};
};
/** @brief Validate closed raw storage and retain a typed, lossless event index. */
Json exportDiagnostics(const std::filesystem::path &directory, std::uint64_t run_id);
} // namespace offline
#endif // DRONE_OFFLINE_DIAGNOSTICS_H

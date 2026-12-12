#pragma once

#include <cstdio>
#include <cstdlib>

// Short-lived input for two-pass asset readers. Read small files in one
// transfer instead of seeking across storage and then replaying every row.
// The stream always closes before its backing bytes are released.
namespace tt::data {
class ReadSnapshot {
public:
    explicit ReadSnapshot(const char* path) {
        stream_ = std::fopen(path, "rb");
        if (!stream_) return;
        if (!std::fseek(stream_, 0, SEEK_END)) {
            const long length = std::ftell(stream_);
            if (length > 0 && length <= 256 * 1024) {
                bytes_ = std::malloc(static_cast<size_t>(length));
                if (bytes_ && !std::fseek(stream_, 0, SEEK_SET) &&
                    std::fread(bytes_, 1, length, stream_) == static_cast<size_t>(length)) {
                    if (FILE* view = fmemopen(bytes_, length, "rb")) {
                        std::fclose(stream_);
                        stream_ = view;
                        return;
                    }
                }
            }
        }
        // On low memory, unsupported seeks or a short read, keep the
        // original parser and validation on a fresh stream.
        std::free(bytes_);
        bytes_ = nullptr;
        std::fclose(stream_);
        stream_ = std::fopen(path, "rb");
    }
    ~ReadSnapshot() {
        if (stream_) std::fclose(stream_);
        std::free(bytes_);
    }
    ReadSnapshot(const ReadSnapshot&) = delete;
    ReadSnapshot& operator=(const ReadSnapshot&) = delete;
    FILE* get() const { return stream_; }

private:
    FILE* stream_ = nullptr;
    void* bytes_ = nullptr;
};
} // namespace tt::data

#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace tt::data {
// Only immutable bundled files are read ahead. No FILE or GPU resources
// cross threads. A joined worker hands off ownership of the bounded bytes.
class SnapshotBytes {
public:
    SnapshotBytes() = default;
    SnapshotBytes(const SnapshotBytes&) = delete;
    SnapshotBytes& operator=(const SnapshotBytes&) = delete;
    ~SnapshotBytes() { reset(); }

    void reset() {
        std::free(bytes_);
        bytes_ = nullptr;
        path_[0] = 0;
        size_ = 0;
    }

    bool matches(const char* path) const { return bytes_ && !std::strcmp(path, path_); }

    // Give repeat readers a fresh cursor without consuming the snapshot.
    // The caller may borrow the stream only for the duration of readFrom.
    template<class Reader>
    bool revisit(const char* path, Reader readFrom) const {
        if (!matches(path)) return false;
        FILE* stream = fmemopen(bytes_, size_, "rb");
        if (!stream) return false;
        const bool ok = readFrom(stream);
        std::fclose(stream);
        return ok;
    }

    bool read(const char* path, size_t limit = 256 * 1024) {
        return readBounded(path, limit < 256 * 1024 ? limit : 256 * 1024);
    }

    // At most one interior instead of a zone, map and ride preview.
    static constexpr size_t kMaxInterior = 512 * 1024;
    bool readInterior(const char* path) { return readBounded(path, kMaxInterior); }

    bool take(SnapshotBytes& other) {
        if (bytes_ || !other.bytes_) return false;
        bytes_ = std::exchange(other.bytes_, nullptr);
        size_ = other.size_;
        std::strcpy(path_, other.path_);
        return true;
    }

private:
    bool readBounded(const char* path, size_t limit) {
        if (bytes_ || std::strlen(path) >= sizeof(path_)) return false;
        FILE* file = std::fopen(path, "rb");
        if (!file) return false;
        if (!std::fseek(file, 0, SEEK_END)) {
            const long length = std::ftell(file);
            if (length > 0 && static_cast<size_t>(length) <= limit &&
                !std::fseek(file, 0, SEEK_SET)) {
                const auto size = static_cast<size_t>(length);
                void* bytes = std::malloc(size);
                if (bytes && std::fread(bytes, 1, size, file) == size) {
                    bytes_ = bytes;
                    size_ = size;
                    std::strcpy(path_, path);
                } else {
                    std::free(bytes);
                }
            }
        }
        std::fclose(file);
        return bytes_ != nullptr;
    }

    friend class ReadSnapshot;
    char path_[112]{};
    void* bytes_ = nullptr;
    size_t size_ = 0;
};

// Short-lived input for two-pass asset readers. The stream always closes
// before its backing bytes are released, including on a parser failure.
class ReadSnapshot {
public:
    enum class OnMiss { Snapshot, Stream };
    explicit ReadSnapshot(const char* path, SnapshotBytes* staged = nullptr, OnMiss miss = OnMiss::Snapshot) {
        const bool hit = staged && staged->matches(path) && storage_.take(*staged);
        if (hit || (miss == OnMiss::Snapshot && storage_.read(path)))
            stream_ = fmemopen(storage_.bytes_, storage_.size_, "rb");
        // Keep the ordinary file path for a missing preview, unsupported
        // seeks, low memory, oversized file or short read.
        if (!stream_) stream_ = std::fopen(path, "rb");
    }
    ~ReadSnapshot() {
        if (stream_) std::fclose(stream_);
    }
    ReadSnapshot(const ReadSnapshot&) = delete;
    ReadSnapshot& operator=(const ReadSnapshot&) = delete;
    FILE* get() const { return stream_; }

private:
    FILE* stream_ = nullptr;
    SnapshotBytes storage_;
};
} // namespace tt::data

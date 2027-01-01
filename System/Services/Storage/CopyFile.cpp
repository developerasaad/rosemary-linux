// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Storage/CopyFile.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <vector>

#include "Foundation/UniqueFd.h"

namespace veyrune::services {
namespace {

// Small enough that a stop is quick on slow storage.
constexpr std::size_t kKernelChunk = std::size_t{4} << 20;
constexpr std::size_t kBufferChunk = std::size_t{1} << 20;

bool matches(const struct stat& info, const SourceState& state) {
  return static_cast<std::uint64_t>(info.st_dev) == state.device &&
         static_cast<std::uint64_t>(info.st_ino) == state.inode &&
         static_cast<std::uint64_t>(info.st_size) == state.size &&
         info.st_mtim.tv_sec == state.modifiedSeconds &&
         info.st_mtim.tv_nsec == state.modifiedNanoseconds;
}

// Whether the kernel cannot copy between these two files itself.
bool unsupported(int error) {
  return error == EXDEV || error == ENOSYS || error == EINVAL || error == EOPNOTSUPP ||
         error == EPERM || error == EBADF;
}

// Moves up to length bytes at offset with read and write.
ssize_t moveBuffered(int in, int out, std::uint64_t offset, std::size_t length,
                     std::vector<char>& buffer) {
  buffer.resize(kBufferChunk);
  ssize_t read = 0;
  do {
    read = pread(in, buffer.data(), std::min(length, buffer.size()), static_cast<off_t>(offset));
  } while (read < 0 && errno == EINTR);
  if (read <= 0) {
    return read;
  }
  std::size_t written = 0;
  while (written < static_cast<std::size_t>(read)) {
    const ssize_t count =
        pwrite(out, buffer.data() + written, static_cast<std::size_t>(read) - written,
               static_cast<off_t>(offset + written));
    if (count < 0 && errno == EINTR) {
      continue;
    }
    if (count <= 0) {
      return -1;
    }
    written += static_cast<std::size_t>(count);
  }
  return read;
}

}  // namespace

bool sourceState(const std::string& path, SourceState& state) {
  struct stat info{};
  if (lstat(path.c_str(), &info) != 0 || !S_ISREG(info.st_mode)) {
    return false;
  }
  state = {.device = static_cast<std::uint64_t>(info.st_dev),
           .inode = static_cast<std::uint64_t>(info.st_ino),
           .size = static_cast<std::uint64_t>(info.st_size),
           .modifiedSeconds = info.st_mtim.tv_sec,
           .modifiedNanoseconds = info.st_mtim.tv_nsec};
  return true;
}

CopyResult copyFile(const std::string& source, const SourceState& state, const std::string& staging,
                    std::uint64_t offset, const TransferControl& control,
                    TransferProgress& progress) {
  // Non-blocking, so that a file replaced by a FIFO cannot stall the worker.
  const foundation::UniqueFd in(
      ::open(source.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
  struct stat info{};
  if (!in || fstat(in.get(), &info) != 0) {
    return {CopyStop::Failed, offset, errno};
  }
  if (!S_ISREG(info.st_mode) || !matches(info, state)) {
    return {CopyStop::Changed, offset, 0};
  }

  // From the start, a new file: one left behind may not be writable.
  if (offset == 0 && unlink(staging.c_str()) != 0 && errno != ENOENT) {
    return {CopyStop::Failed, offset, errno};
  }
  const int flags = O_WRONLY | O_NOFOLLOW | O_CLOEXEC | (offset == 0 ? O_CREAT | O_EXCL : 0);
  const foundation::UniqueFd out(::open(staging.c_str(), flags, S_IRUSR | S_IWUSR));
  if (!out) {
    return {CopyStop::Failed, offset, errno};
  }
  if (offset > 0) {
    struct stat partial{};
    if (fstat(out.get(), &partial) != 0 || static_cast<std::uint64_t>(partial.st_size) < offset) {
      return {CopyStop::Changed, 0, 0};
    }
    if (ftruncate(out.get(), static_cast<off_t>(offset)) != 0) {
      return {CopyStop::Failed, offset, errno};
    }
  }

  bool kernel = true;
  std::vector<char> buffer;
  while (offset < state.size) {
    if (control.cancel.load()) {
      return {CopyStop::Cancelled, offset, 0};
    }
    if (control.pause.load()) {
      // What is kept must survive for a later continuation.
      if (fdatasync(out.get()) != 0) {
        return {CopyStop::Failed, offset, errno};
      }
      return {CopyStop::Paused, offset, 0};
    }
    const auto length =
        static_cast<std::size_t>(std::min<std::uint64_t>(state.size - offset, kKernelChunk));
    ssize_t moved = 0;
    if (kernel) {
      auto from = static_cast<off64_t>(offset);
      auto to = static_cast<off64_t>(offset);
      moved = copy_file_range(in.get(), &from, out.get(), &to, length, 0);
      if (moved < 0 && unsupported(errno)) {
        kernel = false;
        continue;
      }
    } else {
      moved = moveBuffered(in.get(), out.get(), offset, length, buffer);
    }
    if (moved < 0 && errno == EINTR) {
      continue;
    }
    if (moved < 0) {
      return {CopyStop::Failed, offset, errno};
    }
    if (moved == 0) {
      return {CopyStop::Changed, offset, 0};
    }
    offset += static_cast<std::uint64_t>(moved);
    progress.bytesDone += static_cast<std::uint64_t>(moved);
  }

  // The source may have been written to while it was read.
  if (fstat(in.get(), &info) != 0 || !matches(info, state)) {
    return {CopyStop::Changed, offset, 0};
  }
  // Metadata that some filesystems cannot hold is left as it is.
  fchmod(out.get(), info.st_mode & 0777);
  const struct timespec times[2] = {info.st_atim, info.st_mtim};
  futimens(out.get(), times);
  return {CopyStop::Done, offset, 0};
}

}  // namespace veyrune::services

#include "FileIO.hpp"

#include <SDL3/SDL_filesystem.h>

#include <cstring>
#include <limits>
#include <vector>
#include <utility>

#include "../io.hpp"

namespace aurora::card {

FileIO::FileIO(const std::filesystem::path& filename, bool truncate) : m_path(filename) {
  if (m_path.empty()) {
    return;
  }
  auto stream = io::open_file(m_path, truncate ? "w+b" : "r+b");
  m_ready = stream && SDL_CloseIO(stream.release());
}

FileIO::FileIO(FileIO&& other) noexcept {
  m_path = std::move(other.m_path);
  m_ready = std::exchange(other.m_ready, false);
}

FileIO& FileIO::operator=(FileIO&& other) noexcept {
  if (this != &other) {
    m_path = std::move(other.m_path);
    m_ready = std::exchange(other.m_ready, false);
  }
  return *this;
}

bool FileIO::fileRead(void* buf, size_t length, off_t offset) {
  if (!isReady() || offset < 0) {
    return false;
  }
  auto stream = io::open_file(m_path, "rb");
  // Read into our own buffer, then copy. The destination is usually game memory, which a rollback
  // runtime may keep write-protected until the first write touches a page (a user-space write faults once
  // and the page becomes tracked). A read() system call straight into such a page does not fault: the
  // kernel returns EFAULT and the card read fails on one device only, which desyncs an online session.
  // memcpy from user space takes the normal fault path.
  if (!stream) {
    return false;
  }
  std::vector<uint8_t> tmp(length);
  if (!io::read_at(stream.get(), static_cast<uint64_t>(offset), tmp.data(), length)) {
    return false;
  }
  std::memcpy(buf, tmp.data(), length);
  return true;
}

bool FileIO::fileWrite(const void* buf, size_t length, off_t offset) {
  if (!isReady() || offset < 0) {
    return false;
  }
  auto writer = io::open_atomic_file(m_path, io::AtomicFileMode::UpdateExisting);
  return writer && io::write_at(writer.get(), static_cast<uint64_t>(offset), buf, length) && writer.commit();
}

size_t FileIO::fileSize() const {
  SDL_PathInfo info;
  const auto path = io::fs_path_to_string(m_path);
  if (SDL_GetPathInfo(path.c_str(), &info) && info.size <= std::numeric_limits<size_t>::max()) {
    return static_cast<size_t>(info.size);
  }
  return 0;
}

bool FileIO::deleteFile() {
  const auto path = io::fs_path_to_string(m_path);
  if (SDL_RemovePath(path.c_str())) {
    m_ready = false;
    m_path.clear();
    return true;
  }
  return false;
}

FileIO::operator bool() const { return isReady(); }

} // namespace aurora::card

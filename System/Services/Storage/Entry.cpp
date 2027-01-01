// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Storage/Entry.h"

#include <gio/gio.h>
#include <sys/stat.h>

#include <algorithm>
#include <initializer_list>
#include <string_view>
#include <utility>

#include "Foundation/Handle.h"
#include "Foundation/Text.h"
#include "Services/Storage/Paths.h"

namespace veyrune::services {
namespace {

constexpr const char* kAttributes =
    "standard::name,standard::display-name,standard::type,standard::size,standard::is-hidden,"
    "standard::is-backup,standard::is-symlink,standard::content-type,standard::icon,"
    "time::modified,access::can-read,access::can-write,access::can-rename,access::can-delete,"
    "access::can-trash";
constexpr std::size_t kNameBytes = 512;

std::string contentType(GFileInfo* info) {
  const char* type = g_file_info_get_attribute_string(info, G_FILE_ATTRIBUTE_STANDARD_CONTENT_TYPE);
  return type ? type : "application/octet-stream";
}

bool flag(GFileInfo* info, const char* attribute) {
  return g_file_info_get_attribute_boolean(info, attribute) != FALSE;
}

// A kind of file that the freedesktop.org names of its type do not say, as the
// name that icon themes use for it.
const char* category(const std::string& mime) {
  struct Category {
    const char* name;
    std::initializer_list<const char*> types;
  };
  static const Category kCategories[] = {
      {"application-x-archive",
       {"application/zip",
        "application/x-tar",
        "application/x-compressed-tar",
        "application/x-bzip-compressed-tar",
        "application/x-bzip2-compressed-tar",
        "application/x-xz-compressed-tar",
        "application/x-zstd-compressed-tar",
        "application/x-lzma-compressed-tar",
        "application/x-lz4-compressed-tar",
        "application/x-7z-compressed",
        "application/vnd.rar",
        "application/x-rar",
        "application/gzip",
        "application/x-gzip",
        "application/x-bzip",
        "application/x-bzip2",
        "application/x-xz",
        "application/zstd",
        "application/x-lzip",
        "application/x-cpio",
        "application/vnd.ms-cab-compressed",
        "application/java-archive"}},
      {"package-x-generic",
       {"application/vnd.android.package-archive", "application/vnd.flatpak",
        "application/vnd.appimage", "application/x-iso9660-appimage", "application/vnd.snap"}},
      {"application-x-cd-image",
       {"application/x-iso9660-image", "application/x-raw-disk-image",
        "application/x-raw-floppy-disk-image"}},
      {"text-x-script", {"text/x-python",     "text/x-python3",
                         "text/x-csrc",       "text/x-chdr",
                         "text/x-c++src",     "text/x-c++hdr",
                         "text/x-java",       "text/rust",
                         "text/x-go",         "application/javascript",
                         "text/javascript",   "application/x-typescript",
                         "text/x-typescript", "application/x-ruby",
                         "text/x-ruby",       "application/x-perl",
                         "application/x-php", "text/x-lua",
                         "text/x-kotlin",     "text/x-swift",
                         "text/x-csharp",     "text/x-makefile",
                         "text/x-cmake",      "text/x-meson",
                         "text/x-scala",      "text/x-haskell",
                         "text/x-sql",        "application/sql",
                         "text/x-vala",       "text/x-objcsrc",
                         "text/x-fortran",    "text/x-pascal",
                         "text/css"}},
      {"application-x-executable", {"application/x-desktop"}},
      {"application-yaml", {"application/x-yaml", "text/x-yaml"}},
      {"application-x-executable", {"application/x-pie-executable"}},
      {"application-epub+zip", {"application/x-mobipocket-ebook", "application/x-fictionbook+xml"}},
      {"application-certificate", {"application/x-x509-ca-cert", "application/pkix-cert"}},
      {"application-vnd.sqlite3", {"application/x-sqlite3"}},
  };
  for (const Category& each : kCategories) {
    for (const char* type : each.types) {
      if (mime == type) {
        return each.name;
      }
    }
  }
  return nullptr;
}

// The names of a themed icon, without the symbolic forms.
std::vector<std::string> namesOf(GIcon* icon) {
  std::vector<std::string> names;
  if (!icon || !G_IS_THEMED_ICON(icon)) {
    return names;
  }
  for (const char* const* each = g_themed_icon_get_names(G_THEMED_ICON(icon));
       each != nullptr && *each != nullptr; ++each) {
    const std::string name = *each;
    if (!name.ends_with("-symbolic")) {
      names.push_back(name);
    }
  }
  return names;
}

FileEntry entryOf(GFile* file, GFileInfo* info) {
  FileEntry entry;
  const foundation::GCharPtr uri(g_file_get_uri(file));
  entry.uri = uri.get();
  const char* name = g_file_info_get_display_name(info);
  entry.name = displayText(name ? name : "", kNameBytes);
  const GFileType type = g_file_info_get_file_type(info);
  entry.link = g_file_info_get_is_symlink(info) != FALSE;
  entry.folder = type == G_FILE_TYPE_DIRECTORY;
  entry.mime = entry.folder ? std::string("inode/directory") : contentType(info);
  // The icon that GIO gives a folder names the user's special folders.
  std::vector<std::string> own = namesOf(g_file_info_get_icon(info));
  // Without following links a link says nothing of what it points to.
  if (entry.link && type == G_FILE_TYPE_SYMBOLIC_LINK) {
    const foundation::GObjectPtr<GFileInfo> target(
        g_file_query_info(file, "standard::type,standard::content-type,standard::icon",
                          G_FILE_QUERY_INFO_NONE, nullptr, nullptr));
    // GIO answers for a link that leads nowhere with the link itself.
    if (target && g_file_info_get_file_type(target.get()) != G_FILE_TYPE_SYMBOLIC_LINK) {
      entry.folder = g_file_info_get_file_type(target.get()) == G_FILE_TYPE_DIRECTORY;
      entry.mime = entry.folder ? std::string("inode/directory") : contentType(target.get());
      own = namesOf(g_file_info_get_icon(target.get()));
    } else {
      entry.broken = true;
      entry.mime = "inode/symlink";
      own.clear();
    }
  }
  if (entry.folder) {
    entry.icons = std::move(own);
    entry.icons.emplace_back("folder");
  } else {
    entry.icons = fileIconNames(entry.mime);
  }
  entry.hidden = flag(info, G_FILE_ATTRIBUTE_STANDARD_IS_HIDDEN) ||
                 flag(info, G_FILE_ATTRIBUTE_STANDARD_IS_BACKUP);
  entry.size = entry.folder ? 0 : static_cast<std::uint64_t>(g_file_info_get_size(info));
  entry.modified = static_cast<std::int64_t>(
      g_file_info_get_attribute_uint64(info, G_FILE_ATTRIBUTE_TIME_MODIFIED));
  entry.canRead = flag(info, G_FILE_ATTRIBUTE_ACCESS_CAN_READ);
  entry.canWrite = flag(info, G_FILE_ATTRIBUTE_ACCESS_CAN_WRITE);
  entry.canRename = flag(info, G_FILE_ATTRIBUTE_ACCESS_CAN_RENAME);
  entry.canDelete = flag(info, G_FILE_ATTRIBUTE_ACCESS_CAN_DELETE);
  entry.canTrash = flag(info, G_FILE_ATTRIBUTE_ACCESS_CAN_TRASH);
  return entry;
}

// Orders names as people count them, with "file2" before "file10".
std::string collationKey(const std::string& name) {
  const foundation::GCharPtr key(g_utf8_collate_key_for_filename(name.c_str(), -1));
  return key.get();
}

}  // namespace

std::vector<std::string> fileIconNames(const std::string& mime) {
  const foundation::GObjectPtr<GIcon> icon(g_content_type_get_icon(mime.c_str()));
  std::vector<std::string> names = namesOf(icon.get());
  // The type's own name first, then what kind of file it is, then the broader
  // names.
  if (const char* kind = category(mime)) {
    names.insert(names.begin() + (names.empty() ? 0 : 1), kind);
  }
  // A type that is a kind of a broader one, as shared-mime-info says, is shown
  // as that where nothing nearer is drawn.
  struct Broader {
    const char* type;
    const char* name;
  };
  static const Broader kBroader[] = {{"text/plain", "text-x-generic"},
                                     {"application/xml", "application-xml"},
                                     {"application/zip", "application-x-archive"}};
  for (const Broader& each : kBroader) {
    if (mime != each.type && g_content_type_is_a(mime.c_str(), each.type) &&
        std::find(names.begin(), names.end(), each.name) == names.end()) {
      names.emplace_back(each.name);
    }
  }
  return names;
}

std::string typeOfName(const std::string& name) {
  // A name of several types, as .png is also an animated one's, is uncertain;
  // GIO then gives the likeliest.
  const foundation::GCharPtr type(g_content_type_guess(name.c_str(), nullptr, 0, nullptr));
  return type && !g_content_type_is_unknown(type.get()) ? std::string(type.get()) : std::string();
}

std::optional<FileEntry> queryEntry(const std::string& uri) {
  const foundation::GObjectPtr<GFile> file(g_file_new_for_uri(uri.c_str()));
  const foundation::GObjectPtr<GFileInfo> info(g_file_query_info(
      file.get(), kAttributes, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, nullptr, nullptr));
  if (!info) {
    return std::nullopt;
  }
  return entryOf(file.get(), info.get());
}

FolderContents listFolder(const std::string& uri) {
  FolderContents contents;
  const foundation::GObjectPtr<GFile> folder(g_file_new_for_uri(uri.c_str()));
  GError* error = nullptr;
  const foundation::GObjectPtr<GFileEnumerator> children(g_file_enumerate_children(
      folder.get(), kAttributes, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, nullptr, &error));
  if (!children) {
    const foundation::GErrorPtr reason(error);
    contents.error = reason ? reason->message : "The folder can't be opened.";
    return contents;
  }
  while (true) {
    GFileInfo* info = nullptr;
    GFile* child = nullptr;
    if (!g_file_enumerator_iterate(children.get(), &info, &child, nullptr, &error)) {
      const foundation::GErrorPtr reason(error);
      contents.error = reason ? reason->message : "The folder can't be read.";
      break;
    }
    if (!info) {
      break;
    }
    contents.entries.push_back(entryOf(child, info));
  }
  const foundation::GObjectPtr<GFileInfo> self(g_file_query_info(
      folder.get(), G_FILE_ATTRIBUTE_ACCESS_CAN_WRITE, G_FILE_QUERY_INFO_NONE, nullptr, nullptr));
  contents.canWrite = self && flag(self.get(), G_FILE_ATTRIBUTE_ACCESS_CAN_WRITE);
  const foundation::GObjectPtr<GFileInfo> storage(g_file_query_filesystem_info(
      folder.get(), G_FILE_ATTRIBUTE_FILESYSTEM_TYPE, nullptr, nullptr));
  if (storage) {
    const char* type =
        g_file_info_get_attribute_string(storage.get(), G_FILE_ATTRIBUTE_FILESYSTEM_TYPE);
    const std::string_view kind = type ? type : "";
    contents.windowsNames =
        kind == "msdos" || kind == "vfat" || kind == "exfat" || kind == "ntfs" || kind == "fuseblk";
  }
  return contents;
}

std::optional<FileDetails> queryDetails(const std::string& uri) {
  std::optional<FileEntry> entry = queryEntry(uri);
  const std::optional<std::string> path = pathFromUri(uri);
  struct stat info{};
  if (!entry || !path || lstat(path->c_str(), &info) != 0) {
    return std::nullopt;
  }
  FileDetails details;
  details.entry = std::move(*entry);
  details.path = shownName(*path);
  details.mode = info.st_mode;
  details.accessed = info.st_atim.tv_sec;
  const foundation::GObjectPtr<GFile> file(g_file_new_for_uri(uri.c_str()));
  const foundation::GObjectPtr<GFileInfo> owners(
      g_file_query_info(file.get(), "owner::user,owner::group,standard::symlink-target",
                        G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, nullptr, nullptr));
  if (owners) {
    const char* user = g_file_info_get_attribute_string(owners.get(), "owner::user");
    const char* group = g_file_info_get_attribute_string(owners.get(), "owner::group");
    const char* target =
        g_file_info_get_attribute_byte_string(owners.get(), "standard::symlink-target");
    details.owner = user ? displayText(user, kNameBytes) : std::to_string(info.st_uid);
    details.group = group ? displayText(group, kNameBytes) : std::to_string(info.st_gid);
    details.linkTarget = target ? shownName(target) : std::string();
  }
  const foundation::GObjectPtr<GFileInfo> space(g_file_query_filesystem_info(
      file.get(), "filesystem::size,filesystem::free,filesystem::readonly", nullptr, nullptr));
  if (space) {
    details.totalBytes =
        g_file_info_get_attribute_uint64(space.get(), G_FILE_ATTRIBUTE_FILESYSTEM_SIZE);
    details.freeBytes =
        g_file_info_get_attribute_uint64(space.get(), G_FILE_ATTRIBUTE_FILESYSTEM_FREE);
    details.readOnlyStorage = flag(space.get(), G_FILE_ATTRIBUTE_FILESYSTEM_READONLY);
  }
  return details;
}

std::vector<FileEntry> arranged(const std::vector<FileEntry>& entries,
                                const Arrangement& arrangement) {
  struct Keyed {
    std::string name;
    const FileEntry* entry;
  };
  std::vector<Keyed> keyed;
  for (const FileEntry& entry : entries) {
    if (arrangement.showHidden || !entry.hidden) {
      keyed.push_back({collationKey(entry.name), &entry});
    }
  }
  std::stable_sort(keyed.begin(), keyed.end(),
                   [&arrangement](const Keyed& left, const Keyed& right) {
                     const FileEntry& a = *left.entry;
                     const FileEntry& b = *right.entry;
                     if (a.folder != b.folder) {
                       return a.folder;
                     }
                     int order = 0;
                     switch (arrangement.key) {
                       case SortKey::Name:
                         break;
                       case SortKey::Size:
                         order = a.size < b.size ? -1 : a.size > b.size ? 1 : 0;
                         break;
                       case SortKey::Modified:
                         order = a.modified < b.modified ? -1 : a.modified > b.modified ? 1 : 0;
                         break;
                       case SortKey::Type:
                         order = a.mime.compare(b.mime);
                         break;
                     }
                     if (order == 0) {
                       order = left.name.compare(right.name);
                     }
                     return arrangement.ascending ? order < 0 : order > 0;
                   });
  std::vector<FileEntry> shown;
  shown.reserve(keyed.size());
  for (const Keyed& each : keyed) {
    shown.push_back(*each.entry);
  }
  return shown;
}

std::string formattedSize(std::uint64_t bytes) {
  const foundation::GCharPtr text(g_format_size(bytes));
  return text.get();
}

}  // namespace veyrune::services

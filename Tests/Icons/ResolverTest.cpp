// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Icons/Resolver.h"

#include <gtest/gtest.h>
#include <rapidcheck.h>

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "Files.h"
#include "Foundation/MainLoop.h"
#include "Interface/Toolkit/Icons/Loader.h"
#include "Interface/Toolkit/Icons/Raster.h"

namespace veyrune::icons {
namespace {

Resolver openResolver(const std::filesystem::path& data) {
  foundation::Result<Resolver> resolver = Resolver::open(testPaths(data));
  if (!resolver) {
    throw std::runtime_error(resolver.error().describe());
  }
  return std::move(resolver).value();
}

bool contains(const std::filesystem::path& path, const std::string& part) {
  return path.string().find(part) != std::string::npos;
}

// The image that the owner of a view gets.
sk_sp<SkImage> loadImage(Resolver resolver, const ApplicationIcon& icon) {
  foundation::MainLoop loop;
  Loader loader(loop, std::move(resolver));
  sk_sp<SkImage> result;
  const sk_sp<SkImage> cached = loader.load(icon, [&](sk_sp<SkImage> image) {
    result = std::move(image);
    loop.quit();
  });
  if (cached) {
    return cached;
  }
  loop.run();
  return result;
}

// Where an application may have an icon of its own.
enum class Own { None, Themed, Scalable, Pixmap, Absolute, Broken };

// Feature: veyrune-system, Property 7: Icon resolution always yields an image.
// **Validates: Requirements 22.4, 22.5, 22.6**
TEST(Resolver, ResolutionAlwaysYieldsAnImage) {
  const TemporaryDirectory empty;
  const std::vector<std::string> mapped = openResolver(empty.path()).vetrio().names();
  ASSERT_FALSE(mapped.empty());

  EXPECT_TRUE(rc::check(
      "Feature: veyrune-system, Property 7: Icon resolution always yields an image", [&mapped] {
        const Own own = *rc::gen::element(Own::None, Own::Themed, Own::Scalable, Own::Pixmap,
                                          Own::Absolute, Own::Broken);
        const bool known = *rc::gen::arbitrary<bool>();
        ApplicationIcon icon;
        icon.size = *rc::gen::element(16.0F, 24.0F, 32.0F, 48.0F, 60.0F, 64.0F, 128.0F);
        icon.scale = *rc::gen::element(1.0F, 1.5F, 2.0F, 2.75F, 3.0F);
        icon.dark = *rc::gen::arbitrary<bool>();
        if (known) {
          icon.name = *rc::gen::elementOf(mapped);
        } else if (own != Own::None) {
          icon.name = "zz-test-" + *rc::gen::container<std::string>(rc::gen::elementOf(
                                       std::string("abcdefghijklmnopqrstuvwxyz0123456789._-")));
          icon.name.resize(std::min<std::size_t>(icon.name.size(), 40));
          icon.name += "-app";
        } else {
          // Anything a desktop entry might say.
          icon.name =
              *rc::gen::oneOf(rc::gen::arbitrary<std::string>(),
                              rc::gen::element<std::string>(
                                  "", ".", "..", "../../../etc/passwd", "/etc/passwd", "/dev/zero",
                                  "/nonexistent/icon.png", "icon.xpm", std::string(5000, 'a')));
        }

        const TemporaryDirectory data;
        std::filesystem::path file;
        switch (own) {
          case Own::None:
            break;
          case Own::Themed: {
            const std::string side = std::to_string(*rc::gen::element(16, 48, 128, 256, 512));
            file =
                data.writePng("icons/hicolor/" + side + "x" + side + "/apps/" + icon.name + ".png");
            break;
          }
          case Own::Scalable:
            file = data.write("icons/hicolor/scalable/apps/" + icon.name + ".svg", kSquare);
            break;
          case Own::Pixmap:
            file = data.writePng("pixmaps/" + icon.name + ".png");
            break;
          case Own::Absolute:
            file = data.write("opt/application/logo.svg", kSquare);
            icon.name = file.string();
            break;
          case Own::Broken:
            file = data.write("pixmaps/" + icon.name + ".png", "not an image");
            break;
        }

        const Resolver resolver = openResolver(data.path());
        const std::vector<Candidate> candidates = resolver.resolve(icon);
        RC_ASSERT(!candidates.empty());
        for (const Candidate& candidate : candidates) {
          RC_ASSERT(std::filesystem::is_regular_file(candidate.path));
        }
        RC_ASSERT(candidates.back().origin == Origin::Generic);

        const Candidate& first = candidates.front();
        const std::optional<VetrioIcon> target = resolver.vetrio().lookup(icon.name);
        // Vetrio's icon of a name it maps, else the application's own.
        if (target) {
          const std::size_t slash = target->id.find('/');
          RC_ASSERT(first.origin == Origin::Vetrio);
          RC_ASSERT(first.dark == icon.dark);
          RC_ASSERT(first.path.parent_path().filename() == target->id.substr(0, slash));
          RC_ASSERT(first.path.filename().string().starts_with(target->id.substr(slash + 1)));
          RC_ASSERT((target->state.empty() || contains(first.path, "--" + target->state)));
          RC_ASSERT(contains(first.path, "--dark") == icon.dark);
        } else if (own != Own::None) {
          RC_ASSERT(first.origin == Origin::Application);
          RC_ASSERT(first.path == file);
        } else {
          RC_ASSERT(first.origin == Origin::Generic);
          RC_ASSERT(first.dark == icon.dark);
          RC_ASSERT(contains(first.path, "document/executable"));
        }

        const sk_sp<SkImage> image = loadImage(resolver, icon);
        RC_ASSERT(static_cast<bool>(image));
        RC_ASSERT(!isBlank(image));
        RC_ASSERT(std::max(image->width(), image->height()) <= pixelsFor(icon.size, icon.scale));
      }));
}

TEST(Resolver, PrefersAVectorImageOfTheThemeThenTheRasterThatFits) {
  const TemporaryDirectory data;
  const auto small = data.writePng("icons/hicolor/48x48/apps/editor.png");
  const auto large = data.writePng("icons/hicolor/128x128@2/apps/editor.png");
  const auto path = [&data](const char* name, float size, float scale) {
    return openResolver(data.path())
        .resolve(ApplicationIcon{.name = name, .size = size, .scale = scale})
        .front()
        .path;
  };
  EXPECT_EQ(path("editor", 24, 1), small);
  EXPECT_EQ(path("editor.png", 60, 2.75F), large);
  const auto scalable = data.write("icons/hicolor/scalable/apps/editor.svg", kSquare);
  EXPECT_EQ(path("editor", 24, 1), scalable);
  EXPECT_EQ(path("editor", 60, 2.75F), scalable);
}

TEST(Resolver, ShowsVetrioForAMappedNameThatTheApplicationAlsoHas) {
  const TemporaryDirectory data;
  data.writePng("icons/hicolor/48x48/apps/utilities-terminal.png");
  const Resolver resolver = openResolver(data.path());
  const Candidate first = resolver.resolve(ApplicationIcon{.name = "utilities-terminal"}).front();
  EXPECT_EQ(first.origin, Origin::Vetrio);
  EXPECT_EQ(first.path, kVetrio / "svg/application/terminal.svg");
}

TEST(Resolver, GivesAFileAGenericDocumentAndNeverAnExecutable) {
  const TemporaryDirectory data;
  const Resolver resolver = openResolver(data.path());
  const std::vector<Candidate> unknown =
      resolver.resolve(FileIcon{.names = {"zz-unheard-of", "zz-unheard-of-x-generic"}});
  ASSERT_FALSE(unknown.empty());
  EXPECT_EQ(unknown.front().path, kVetrio / "svg/document/generic.svg");
  const std::vector<Candidate> text =
      resolver.resolve(FileIcon{.names = {"zz-unheard-of", "text-x-generic"}});
  ASSERT_FALSE(text.empty());
  EXPECT_EQ(text.front().origin, Origin::Vetrio);
}

TEST(Resolver, GoesOnToTheNextNameWhereAnIconFileIsMissing) {
  const TemporaryDirectory package;
  package.write("index.tsv",
                "icon\tdocument/generic\t-\tlight\t-\t0\tgeneric.svg\n"
                "icon\tdocument/executable\t-\tlight\t-\t0\tgeneric.svg\n"
                "icon\tdocument/gone\t-\tlight\t-\t0\tgone.svg\n"
                "icon\tdocument/text\t-\tlight\t-\t0\ttext.svg\n"
                "name\tapplication-x-generic\tdocument/generic\t-\n"
                "name\tapplication-x-executable\tdocument/executable\t-\n"
                "name\ttext-plain\tdocument/gone\t-\n"
                "name\ttext-x-generic\tdocument/text\t-\n");
  package.write("generic.svg", kSquare);
  package.write("text.svg", kSquare);
  IconPaths paths;
  paths.vetrio = package.path();
  const foundation::Result<Resolver> resolver = Resolver::open(paths);
  ASSERT_TRUE(resolver);
  const std::vector<Candidate> text = resolver.value().resolve(
      FileIcon{.names = {"text-plain", "text-x-generic", "application-x-generic"}});
  ASSERT_GE(text.size(), 2U);
  EXPECT_EQ(text.front().path, package.path() / "text.svg");
  EXPECT_EQ(text.front().origin, Origin::Vetrio);
  EXPECT_EQ(text.back().path, package.path() / "generic.svg");
}

TEST(Resolver, LooksUpOnlyPlainNamesInThemes) {
  const TemporaryDirectory data;
  data.writePng("icons/hicolor/48x48/outside.png");
  data.writePng("outside.png");
  const Resolver resolver = openResolver(data.path());
  for (const char* const name :
       {"../outside", "../../../outside", ".hidden", "a/b", "outside.xpm"}) {
    EXPECT_EQ(resolver.resolve(ApplicationIcon{.name = name}).front().origin, Origin::Generic)
        << name;
  }
}

TEST(Resolver, ChoosesTheOpticalSizeAndAppearanceFromVetrio) {
  const TemporaryDirectory data;
  const Resolver resolver = openResolver(data.path());
  const auto path = [&resolver](float size, float scale, bool dark) {
    return resolver
        .resolve(ApplicationIcon{
            .name = "utilities-terminal", .size = size, .scale = scale, .dark = dark})
        .front()
        .path;
  };
  EXPECT_EQ(path(24, 2.75F, false), kVetrio / "svg/application/terminal--compact.svg");
  EXPECT_EQ(path(60, 2.75F, false), kVetrio / "svg/application/terminal.svg");
  EXPECT_EQ(path(24, 2.75F, true), kVetrio / "svg/application/terminal--dark.svg");
  EXPECT_EQ(path(60, 2.75F, true), kVetrio / "svg/application/terminal--dark.svg");
}

TEST(Resolver, HasEverySymbolOfTheShell) {
  const TemporaryDirectory data;
  const Resolver resolver = openResolver(data.path());
  const std::vector<std::pair<std::string, std::vector<std::string>>> symbols = {
      {"status/wifi",
       {"", "off", "disconnected", "connecting", "searching", "low", "medium", "full", "limited",
        "secured-low", "secured-medium"}},
      {"status/battery",
       {"", "empty", "caution", "low", "level-50-charging", "level-90", "full", "charging",
        "missing", "unknown"}},
      {"status/bluetooth", {"", "on", "off", "connected", "unavailable"}},
      {"status/volume", {"", "muted", "zero", "low", "medium", "high", "unavailable"}},
      {"status/brightness", {"", "low", "medium", "high"}},
      {"status/flashlight", {""}},
      {"action/power", {""}},
      {"action/restart", {""}},
      {"action/lock", {""}},
      {"action/back", {""}},
      {"action/check", {""}},
      {"action/close", {""}},
      {"action/more", {""}},
      {"action/search", {""}},
      {"action/settings", {""}},
      {"action/open", {""}},
      {"action/open-with", {""}},
      {"action/cut", {""}},
      {"action/copy", {""}},
      {"action/paste", {""}},
      {"action/duplicate", {""}},
      {"action/move", {""}},
      {"action/rename", {""}},
      {"action/delete", {""}},
      {"action/delete-permanently", {""}},
      {"action/empty-trash", {""}},
      {"action/restore-from-trash", {""}},
      {"action/new-file", {""}},
      {"action/new-folder", {""}},
      {"action/select-all", {""}},
      {"action/info", {""}},
      {"action/reveal-in-folder", {""}},
      {"action/sort-asc", {""}},
      {"action/view-grid", {""}},
      {"action/view-list", {""}},
  };
  for (const auto& [id, states] : symbols) {
    for (const std::string& state : states) {
      const std::vector<Candidate> found = resolver.resolve(SymbolIcon{.id = id, .state = state});
      ASSERT_EQ(found.front().origin, Origin::Vetrio) << id << ' ' << state;
      EXPECT_TRUE(state.empty() || contains(found.front().path, "--" + state))
          << id << ' ' << state;
      const auto image = decodeIcon(found.front().path, 66, SK_ColorRED);
      ASSERT_TRUE(image) << image.error().describe();
      EXPECT_FALSE(isBlank(image.value())) << id << ' ' << state;
    }
  }
  EXPECT_EQ(resolver.resolve(SymbolIcon{.id = "status/nothing"}).front().origin, Origin::Generic);
}

TEST(Resolver, NeedsTheVetrioPackage) {
  IconPaths paths;
  paths.vetrio = "/nonexistent";
  EXPECT_FALSE(Resolver::open(paths));
}

}  // namespace
}  // namespace veyrune::icons

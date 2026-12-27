/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 *
 */

// Based on the ScummVM 2.5.1 (GPLv2+) files detection.cpp and metaengine.cpp

#include "base/plugins.h"

#include "common/algorithm.h"
#include "common/ptr.h"
#include "common/savefile.h"
#include "common/system.h"

#include "engines/advancedDetector.h"
#include "engines/savestate.h"

#include "petka/petka.h"

static const PlainGameDescriptor petkaGames[] = {
	{"petka1", "Red Comrades Save the Galaxy"},
	{0, 0}
};

namespace Petka {

// what tools/petka makes, so there is no checksum to know it by
static const ADGameDescription gameDescriptions[] = {
	{
		"petka1",
		0,
		{
			{"main.pk", 0, 0, -1},
			{"part1.pk", 0, 0, -1},
			AD_LISTEND
		},
		Common::RU_RUS,
		Common::kPlatformWindows,
		ADGF_NO_FLAGS,
		GUIO0()
	},
	AD_TABLE_END_MARKER
};

} // End of namespace Petka

class PetkaMetaEngine : public AdvancedMetaEngine {
public:
	PetkaMetaEngine() : AdvancedMetaEngine(Petka::gameDescriptions, sizeof(ADGameDescription), petkaGames) {}

	const char *getEngineID() const { return "petka"; }
	const char *getName() const { return "Petka"; }
	const char *getOriginalCopyright() const { return "Red Comrades (C) S.K.I.F."; }

	bool createInstance(OSystem *syst, Engine **engine, const ADGameDescription *desc) const {
		if (desc)
			*engine = new Petka::PetkaEngine(syst, desc);
		return desc != 0;
	}

	bool hasFeature(MetaEngineFeature f) const {
		return
			f == kSupportsListSaves ||
			f == kSupportsLoadingDuringStartup ||
			f == kSupportsDeleteSave ||
			f == kSavesSupportMetaInfo ||
			f == kSavesSupportThumbnail ||
			f == kSavesSupportCreationDate ||
			f == kSavesSupportPlayTime;
	}

	int getMaximumSaveSlot() const { return 17; }

	SaveStateList listSaves(const char *target) const {
		Common::SaveFileManager *man = g_system->getSavefileManager();
		SaveStateList list;
		const Common::StringArray names = man->listSavefiles(Common::String::format("%s.s??", target));
		for (uint i = 0; i < names.size(); ++i) {
			const int slot = atoi(names[i].c_str() + names[i].size() - 2);
			if (slot < 0 || slot > getMaximumSaveSlot())
				continue;
			Common::ScopedPtr<Common::InSaveFile> in(man->openForLoading(names[i]));
			SaveStateDescriptor desc;
			if (in && Petka::readSaveHeader(*in, desc)) {
				desc.setSaveSlot(slot);
				list.push_back(desc);
			}
		}
		return list;
	}

	void removeSaveState(const char *target, int slot) const {
		g_system->getSavefileManager()->removeSavefile(Petka::generateSaveName(slot, target));
	}

	SaveStateDescriptor querySaveMetaInfos(const char *target, int slot) const {
		Common::ScopedPtr<Common::InSaveFile> in(g_system->getSavefileManager()->openForLoading(Petka::generateSaveName(slot, target)));
		SaveStateDescriptor desc;
		if (in && Petka::readSaveHeader(*in, desc, false)) {
			desc.setSaveSlot(slot);
			return desc;
		}
		return SaveStateDescriptor();
	}
};

#if PLUGIN_ENABLED_DYNAMIC(PETKA)
	REGISTER_PLUGIN_DYNAMIC(PETKA, PLUGIN_TYPE_ENGINE, PetkaMetaEngine);
#else
	REGISTER_PLUGIN_STATIC(PETKA, PLUGIN_TYPE_ENGINE, PetkaMetaEngine);
#endif

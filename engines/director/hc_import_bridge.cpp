/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License that published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "common/debug.h"
#include "common/macresman.h"
#include "common/stream.h"
#include "common/textconsole.h"

#include "director/archive.h"

#include "hc/hcnb.h"
#include "hc/mcio.h"

namespace Director {

static byte *readWholeStream(Common::SeekableReadStream *stream, uint32 &size) {
	size = stream->size();
	byte *data = (byte *)malloc(size);
	if (!data || stream->read(data, size) != size) {
		free(data);
		return nullptr;
	}
	return data;
}

// PoC: snapshot every button's imported rect/atts (card and
// background buttons alike) so an ephemeral stack can revert
// them when a card is left -- see MCHcbutton::saveorig/revert.
static void snapshotButtonOriginals(MCHcstak *stack) {
	if (!stack)
		return;
	auto snapButtons = [](MCHcbutton *buttons) {
		if (!buttons)
			return;
		MCHcbutton *first = buttons;
		MCHcbutton *button = first;
		do {
			button->saveorig();
			button = button->next();
		} while (button && button != first);
	};
	if (stack->hccards) {
		MCHccard *first = stack->hccards;
		MCHccard *card = first;
		do {
			snapButtons(card->hcbuttons);
			card = card->next();
		} while (card && card != first);
	}
	if (stack->hcbkgds) {
		MCHcbkgd *first = stack->hcbkgds;
		MCHcbkgd *bkgd = first;
		do {
			snapButtons(bkgd->hcbuttons);
			bkgd = bkgd->next();
		} while (bkgd && bkgd != first);
	}
}

IO_stat hc_import_buffer(const Common::Path &path, MCHcstak *&stackPtr) {
	stackPtr = nullptr;

	// ScummVM splits data and resource forks (raw, MacBinary, AppleDouble
	// sidecars, ...) so the importer only sees the two bare forks.
	Common::SeekableReadStream *dataFork = Common::MacResManager::openFileOrDataFork(path);
	if (!dataFork) {
		warning("hcImportBuffer(): cannot open data fork for '%s'", path.toString('/').c_str());
		return IO_ERROR;
	}
	uint32 dataSize = 0;
	byte *data = readWholeStream(dataFork, dataSize);
	delete dataFork;
	if (!data) {
		warning("hcImportBuffer(): cannot read data fork for '%s'", path.toString('/').c_str());
		return IO_ERROR;
	}

	byte *rdata = nullptr;
	uint32 rsize = 0;
	MacArchive macArchive;
	if (macArchive.openFile(path)) {
		Common::SeekableReadStream *rstream = macArchive.getResForkStream();
		if (rstream) {
			rdata = readWholeStream(rstream, rsize);
			delete rstream;
			if (!rdata)
				warning("hcImportBuffer(): cannot read resource fork for '%s'", path.toString('/').c_str());
		}
	}

	MCStringRef nameRef;
	if (!MCStringCreateWithCString(path.toString('/').c_str(), nameRef)) {
		warning("hcImportBuffer(): failed to create string for '%s'", path.toString('/').c_str());
		free(data);
		free(rdata);
		return IO_ERROR;
	}

	IO_handle p_stream = MCS_fakeopen(data, dataSize);
	IO_handle r_stream = rdata ? MCS_fakeopen(rdata, rsize) : nil;
	if (!p_stream || (rdata && !r_stream)) {
		warning("hcImportBuffer(): MCS_fakeopen failed for '%s'", path.toString('/').c_str());
		if (p_stream)
			MCS_close(p_stream);
		MCValueRelease(nameRef);
		free(data);
		free(rdata);
		return IO_ERROR;
	}

	// Both buffers are only read while the import runs.
	IO_stat stat = hc_import(nameRef, p_stream, r_stream, stackPtr);
	if (stat == IO_NORMAL && stackPtr)
		snapshotButtonOriginals(stackPtr);
	MCS_close(p_stream);
	if (r_stream)
		MCS_close(r_stream);
	MCValueRelease(nameRef);
	free(data);
	free(rdata);

	debugC(1, "hcImportBuffer(): '%s' (%u+%u bytes) -> stat=%d stack=%p",
	       path.toString('/').c_str(), dataSize, rsize, (int)stat, (const void *)stackPtr);

	return stat;
}

} // End of namespace Director

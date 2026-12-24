/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#ifndef DIRECTOR_HC_IMPORT_BRIDGE_H
#define DIRECTOR_HC_IMPORT_BRIDGE_H

#include "common/path.h"
#include "common/scummsys.h"

#include "hc/typedefs.h"

class MCHcstak;

namespace Director {

// Import the HyperCard stack at path (found via SearchMan). ScummVM splits
// the file into its data and resource forks; both buffers are only read
// while the import runs.
// On success stackPtr is the imported stack, owned by the caller (kept in
// hcStacks and deleted when the run ends); it is nullptr on failure.
IO_stat hc_import_buffer(const Common::Path &path, MCHcstak *&stackPtr);

} // End of namespace Director

#endif

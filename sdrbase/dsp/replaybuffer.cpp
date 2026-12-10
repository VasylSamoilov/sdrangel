///////////////////////////////////////////////////////////////////////////////////
// Copyright (C) 2026 Vasyl Samoilov                                             //
//                                                                               //
// This program is free software; you can redistribute it and/or modify          //
// it under the terms of the GNU General Public License as published by          //
// the Free Software Foundation as version 3 of the License, or                  //
// (at your option) any later version.                                           //
//                                                                               //
// This program is distributed in the hope that it will be useful,               //
// but WITHOUT ANY WARRANTY; without even the implied warranty of                //
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the                  //
// GNU General Public License V3 for more details.                               //
//                                                                               //
// You should have received a copy of the GNU General Public License             //
// along with this program. If not, see <http://www.gnu.org/licenses/>.          //
///////////////////////////////////////////////////////////////////////////////////

#include "dsp/replaybuffer.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

quint64 replayBufferPhysicalMemory()
{
#if defined(_WIN32)
    MEMORYSTATUSEX status;
    status.dwLength = sizeof(status);

    if (GlobalMemoryStatusEx(&status)) {
        return (quint64) status.ullTotalPhys;
    }

    return 0;
#else
    const long pages = sysconf(_SC_PHYS_PAGES);
    const long pageSize = sysconf(_SC_PAGE_SIZE);

    if ((pages > 0) && (pageSize > 0)) {
        return (quint64) pages * (quint64) pageSize;
    }

    return 0;
#endif
}

std::size_t replayBufferLimitSize(std::size_t size, std::size_t valueSize)
{
    const quint64 physicalMemory = replayBufferPhysicalMemory();

    if ((physicalMemory == 0) || (valueSize == 0)) {
        return size;
    }

    const std::size_t maxSize = ((std::size_t) (physicalMemory / 2 / valueSize)) & ~((std::size_t) 1);

    if (size <= maxSize) {
        return size;
    }

    qWarning() << "ReplayBuffer::setSize:" << (quint64) size * valueSize << "bytes asked: limited to half of the physical memory,"
        << (quint64) maxSize * valueSize << "bytes";
    return maxSize;
}

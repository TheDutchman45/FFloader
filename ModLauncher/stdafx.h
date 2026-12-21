/*
*
* Copyright 2016 Activision Publishing, Inc.
*
* Licensed under the Apache License, Version 2.0 (the "License");
* you may not use this file except in compliance with the License.
* You may obtain a copy of the License at
*
*   http://www.apache.org/licenses/LICENSE-2.0
*
* Unless required by applicable law or agreed to in writing, software
* distributed under the License is distributed on an "AS IS" BASIS,
* WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
* See the License for the specific language governing permissions and
* limitations under the License.
*
* Modified for FFloader (2026): the stdext shim below, so Qt 5.15 builds with Visual Studio 2026. See README.md.
*
*/

#pragma once

// Qt 5.15's headers call stdext::make_checked_array_iterator, which the Visual Studio 2026 STL (MSVC 19.50)
// removed. An unchecked stand-in, only where it's missing.
#if defined(_MSC_VER) && _MSC_VER >= 1950
#include <cstddef>
namespace stdext
{
	template <class T> inline T* make_checked_array_iterator(T* Ptr, std::size_t, std::size_t = 0) { return Ptr; }
}
#endif

#include <QtWidgets/QtWidgets>
#include "steam_api.h"
#include "dvar.h"

class mlMainWindow;
class mlExport2BinWidget;

// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

namespace dxca {

template <class... Ts>
struct Overloaded : Ts... {
  using Ts::operator()...;
};

template <class... Ts>
Overloaded(Ts...) -> Overloaded<Ts...>;

}  // namespace dxca

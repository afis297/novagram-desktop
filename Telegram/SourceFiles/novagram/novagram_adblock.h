/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include <QtCore/QString>
#include <vector>

class PeerId;

namespace Novagram::AdBlock {

[[nodiscard]] bool IsEnabled();
void SetEnabled(bool enabled);

[[nodiscard]] bool IsWhitelisted(uint64 peerBareId);
[[nodiscard]] const QSet<uint64> &Whitelist();
void AddToWhitelist(uint64 peerBareId);
void RemoveFromWhitelist(uint64 peerBareId);
void ToggleWhitelist(uint64 peerBareId);

[[nodiscard]] bool ShouldHideSponsored(uint64 peerBareId);
[[nodiscard]] bool ShouldHidePromoProxy();

} // namespace Novagram::AdBlock

#pragma once

// The mod garages sell the upgrade parts whose assets have a shop entry
// (format.md 7.4). The game still reads data\shopping.dat; after it loaded
// the car mod prices, a part's price and name come from its asset and the
// parts the file lacks are added, and after it loaded the items of a mod
// garage (the shops carmod1, carmod2, carmod3), the list follows the
// garages the assets name: parts the vehicle takes are added, parts not sold
// there removed. A part without a GXT name tag gets a key of its own whose
// text is the asset's name, and its key is added to the shop's item keys, so
// buying it works as for a vanilla part.
namespace vehicle {

// Verifies the sites and queues the hooks; all or none.
bool CreateShopHooks();

}  // namespace vehicle

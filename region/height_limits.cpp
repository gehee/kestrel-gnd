// How high a small drone may be flown for fun in each country, for AR panel > Ceiling
// (zones.hpp). Kept by hand.
//
// One line per country, under its ISO 3166 code (as zones_data.cpp has it), each citing the
// text it comes from and when that was read. The figure is for a pilot with no special
// authorisation, a drone of about 250 g to 1 kg, in uncontrolled airspace, outside any local
// zone (near an airport, a town or a border it is often lower, or no flying at all). Feet are
// taken down to a whole metre. metres 0: looked up, and no one figure holds; why says so in
// the picture, and the pilot sets the height.
//
// Not from memory, and not 120 m because most have it: Bosnia has 30, Brazil 60, Japan 150.
// A country is added only with its authority's text, or its law's, in hand. One that is not
// here is not known, and is said to be.

#include "region/zones.hpp"

namespace zones {
namespace data {

#define EASA(cc) { cc, 120, "", \
    "EU 2019/947 UAS.OPEN.010(2), consolidated 2025-05-01: 120 m from the closest point of the surface", "2026-12-24" }

const HeightLimit kHeightLimits[] = {
    // European Union: the open category. States may set lower limits in zones of their own.
    EASA("AT"), EASA("BE"), EASA("BG"), EASA("HR"), EASA("CY"),
    EASA("CZ"), EASA("DK"), EASA("EE"), EASA("FI"), EASA("FR"),
    EASA("DE"), EASA("GR"), EASA("HU"), EASA("IE"), EASA("IT"),
    EASA("LV"), EASA("LT"), EASA("LU"), EASA("MT"), EASA("NL"),
    EASA("PL"), EASA("PT"), EASA("RO"), EASA("SK"), EASA("SI"),
    EASA("ES"), EASA("SE"),
    // States and territories that take the EU rule in, or copy it.
    { "NO", 120, "",
      "luftfartstilsynet.no, open category, 2025-08-15: within 120 m of the closest point of the earth", "2026-12-24" },
    { "SJ", 120, "",
      "Norway's drone regulations, which apply including Svalbard: 120 m (luftfartstilsynet.no)", "2026-12-24" },
    { "IS", 120, "",
      "Regulation 1360/2024, which brings in EU 2019/947: 120 m", "2026-12-24" },
    { "LI", 120, "",
      "EU 2019/947 in the EEA agreement (efta.int/eea-lex/32019r0947): 120 m", "2026-12-24" },
    { "CH", 120, "",
      "bazl.admin.ch, flight rules for drones: 120 m above ground level", "2026-12-24" },
    { "FO", 120, "",
      "Order 113 of 2024-01-31 (retsinformation.dk): 120 m from the closest point of the surface", "2026-12-24" },
    { "ME", 120, "",
      "caa.me, open category conditions, 2025-07: 120 m from the closest point of the surface", "2026-12-24" },
    { "MK", 120, "",
      "Regulation 115/24, EU 2019/947 as translated by caa.gov.mk: 120 m", "2026-12-24" },
    { "AL", 120, "",
      "Order 143 of 2022-07-18 (aac.gov.al): 120 m from the closest point of the surface", "2026-12-24" },
    { "AD", 120, "",
      "Decret 316/2025 art. 4(4), BOPA 105: 120 m above the ground", "2026-12-24" },
    // The rest of Europe.
    { "GB", 120, "",
      "CAA Drone and Model Aircraft Code (caa.co.uk), with the 2026 class rules: 120 m from the closest point of the surface", "2026-12-24" },
    { "IM", 121, "",
      "Small Unmanned Aircraft Order 2020 (SD 2020/0135) art. 10: 400 ft above the surface", "2026-12-24" },
    { "GG", 121, "",
      "airport.gg UAS guidance, 2020-08-01: 400 ft above ground level", "2026-12-24" },
    { "JE", 121, "",
      "ports.je JJ-DOC-215 issue 4, 2023-05-27: 400 ft above the surface", "2026-12-24" },
    { "SM", 120, "",
      "CAA San Marino CAR OPS 4 rev 06, 2022-01-01: 120 m above ground level", "2026-12-24" },
    { "TR", 120, "",
      "SHGM SHT-IHA rev of 2026-07-30: 120 m for the amateur class, in green zones", "2026-12-24" },
    { "BA", 30, "",
      "BHDCA rulebook 51/20 (bhdca.gov.ba): 30 m above ground level, open category", "2026-12-24" },
    { "RS", 100, "",
      "Sl. gl. RS 1/20 art. 7 (cad.gov.rs): 100 m above ground; 120 m is announced for 2027-03-01", "2026-12-24" },
    { "GL", 100, "",
      "droneregler.dk, Greenland: 100 m above ground level", "2026-12-24" },
    { "BY", 0, "PRIVATE DRONES ARE BANNED",
      "Decree 297 of 2023-09-25 (pravo.by)", "2026-12-24" },
    { "GI", 0, "EVERY FLIGHT NEEDS A PERMIT",
      "gibraltar.gov.gi/civil-aviation/sua", "2026-12-24" },
    { "MC", 0, "FLIGHTS NEED APPROVAL",
      "monentreprise.gouv.mc, drones over 100 g, 2023-03-20", "2026-12-24" },
    { "MD", 0, "FLIGHTS NEED PERMISSION",
      "caa.md guide: written permission for every category (the decree HG 949/2022 has 120 m)", "2026-12-24" },
    // The Americas.
    { "US", 121, "",
      "49 USC 44809(a)(6), faa.gov/uas/recreational_flyers: 400 ft above ground level, class G airspace", "2026-12-24" },
    { "CA", 122, "",
      "CAR 901.25 and tc.canada.ca: 400 ft (122 m) above ground level (advice only under 250 g)", "2026-12-24" },
    { "MX", 122, "",
      "NOM-107-SCT3-2019 5.1.1 (dof.gob.mx): 122 m, micro class up to 2 kg", "2026-12-24" },
    { "BR", 60, "",
      "DECEA ICA 100-40, in force 2026-07-01, art. 32: 60 m above ground level for recreation", "2026-12-24" },
    { "AR", 122, "",
      "ANAC resolution 550/2025 (argentina.gob.ar): 122 m, open category", "2026-12-24" },
    { "UY", 120, "",
      "DINACIA resolution 291/2014: 120 m above ground level", "2026-12-24" },
    { "CR", 120, "",
      "DGAC AIC series C, RPAS: 400 ft (120 m) above ground level", "2026-12-24" },
    { "PE", 0, "NO LIMIT SET FOR SMALL ONES",
      "DS 012-2026-MTC: recreational drones under 2 kg are outside the rules", "2026-12-24" },
    { "CL", 0, "THE RULE IS NOT CLEAR",
      "DAN 91 and DAN 151 (dgac.gob.cl): two texts, neither read for hobby flying", "2026-12-24" },
    // Asia and the Pacific.
    { "AU", 120, "",
      "CASA AC 101-03 and AC 101-01: 400 ft (120 m) above the ground or water directly below", "2026-12-24" },
    { "NZ", 120, "",
      "Part 101 and AC101-1 of 2025-12-22 (aviation.govt.nz): 120 m above ground level", "2026-12-24" },
    { "JP", 150, "",
      "mlit.go.jp koku_tk10_000004: 150 m above the ground or water", "2026-12-24" },
    { "KR", 150, "",
      "easylaw.go.kr, unmanned aircraft: 150 m above the ground, water or the top of what is below", "2026-12-24" },
    { "TW", 121, "",
      "Civil Aviation Act art. 99-14 (law.moj.gov.tw): 400 ft above the ground or water", "2026-12-24" },
    { "IN", 120, "",
      "Drone Rules 2021, green zone (pib.gov.in PRID 1749154): 400 ft or 120 m; 60 m within 8 to 12 km of an airport", "2026-12-24" },
    { "TH", 90, "",
      "thailand.go.th, 2026-02-06: 90 m (300 ft)", "2026-12-24" },
    { "IL", 50, "",
      "CAAI guide for sport and leisure drones (gov.il): 50 m above the ground", "2026-12-24" },
    { "CN", 0, "50 M UNDER 250 G, 120 M ABOVE IT",
      "State Council order 761 art. 19 and 62, in force 2024-01-01: 50 m micro, 120 m light", "2026-12-24" },
    { "HK", 0, "30 M UP TO 250 G, 90 M ABOVE IT",
      "CAD Safety Requirements Document issue 2, 2025-07: 100 ft category A1, 300 ft A2", "2026-12-24" },
    { "SG", 0, "60 M IS COUNTED FROM THE SEA THERE",
      "caas.gov.sg, operator and activity permits, 2026-05-09: 200 ft above mean sea level", "2026-12-24" },
    { "KZ", 0, "200 M, OR 50 M IN CONTROLLED AIRSPACE",
      "gov.kz UAS rules of 2023-11, 7: true height 200 m uncontrolled, 50 m controlled", "2026-12-24" },
    { "MY", 0, "EVERY FLIGHT NEEDS A PERMIT",
      "caam.gov.my, unmanned aircraft systems", "2026-12-24" },
    { "AE", 0, "FLYING NEEDS A LICENCE",
      "GCAA CAR-UAR issue 02 (400 ft for those licensed)", "2026-12-24" },
    // Africa.
    { "ZA", 0, "THE RULE IS NOT CLEAR: 46 M OR 120 M",
      "caa.co.za industry-information/uas: 150 ft without approval; what it covers is not clear", "2026-12-24" },
    { "NG", 121, "",
      "Nig.CARs part 21, 21.1.1.5 (ncaa.gov.ng), 2023: 400 ft above ground level", "2026-12-24" },
};
#undef EASA
const int kHeightLimitCount = (int)(sizeof(kHeightLimits) / sizeof(kHeightLimits[0]));

}  // namespace data

const HeightLimit* height_limit(int c) {
    if (c < 0 || c >= country_count()) return nullptr;
    const std::string code = country(c).code;
    for (int i = 0; i < data::kHeightLimitCount; i++)
        if (code == data::kHeightLimits[i].country) return &data::kHeightLimits[i];
    return nullptr;
}

}  // namespace zones

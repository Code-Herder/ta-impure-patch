// Every rule number of the prototype. The systems read these each tick, so a value changed in the
// Tuning panel (or in the console, on `window.po.world.cfg`) applies at once.
// Distances are world pixels, times are seconds, rates are per second.

export const config = {
  sim: {
    hz: 30,             // fixed simulation steps per second
    seed: 7,            // the wild packs' dice
  },

  // Units answer to command only inside the range of their Commander or of a Field HQ of their
  // faction, each wider than any supply area. One left outside all of them shuts down where it
  // stands until a range covers it again (systems/leash.js).
  command: {
    range: 1200,          // the Commander's
    fieldHqRange: 1200,   // a finished Field HQ's
  },

  // Energy a unit carries. Per-unit capacity and drain are in data/units.js.
  fuel: {
    enabled: true,
    lowWarning: 0.25,         // fraction under which the unit's bar turns red
  },

  // Supply areas (sim/supply.js): where a store feeds units fuel and repairs, and where two
  // stores that share pass metal and energy to each other.
  supply: {
    radius: 230,          // the Commander's and an HQ's
    deployedFactor: 2,    // a deployed HQ's area is this many times as wide
    recharge: 14,         // fuel a unit takes per second, paid in energy
    repair: 0.01,         // share of its armour a unit gets back per second
    repairMetal: 0.1,     // metal per point of armour repaired
    areaStorage: 500,     // metal, and energy, a point of interest's own store holds
    enemyGroundBlocksEnergy: true,  // inside an enemy-held field no supply area gives fuel
  },

  // Multipliers over every unit's own fuel figures, so one slider retunes the whole army.
  fuelScale: { move: 1, shot: 1 },

  move: {
    keepPace: true,     // units ordered together walk at the pace of the slowest of them
  },

  combat: {
    friendlyFire: false,
    shellScatter: 16,   // how far a shell may land from its aim point
  },

  build: {
    range: 70,                    // how close the Commander stands to the edge of what it builds
    blockedWhileContested: true,  // work halts while an enemy is within contestRadius of the site
    contestRadius: 160,
  },

  // Metal fields (sim/field.js). What is built in one belongs to it: its extractors run on its
  // own store's energy; the game's own figures are 3 used and 20 made by a solar collector.
  field: {
    mexIncome: 2.0,     // metal an extractor makes on a patch of richness 1, fully powered
    mexEnergy: 3,       // energy an extractor needs
    solarEnergy: 20,    // energy a solar collector makes
  },

  // The enemy's bases.
  enemy: {
    defencePower: 1,    // multiplies the static defences' damage, which is the game's own
  },

  // A held field runs itself (sim/site.js): its HQ's bay keeps builders and a regiment, paid by
  // the field's own store; the builders mend what is damaged and rebuild what was destroyed where
  // it stood. A wild base is run the same way, and also extends its perimeter.
  site: {
    ai: true,
    builders: 2,          // construction units the bay keeps
    regiment: 5,          // fighting units a field of the player's faction keeps
    floor: 0.5,           // the bay spends only while the store's metal is above this share
    bayPower: 200,
    mendReach: 90,        // how near a builder stands to what it mends
    darkAt: 0.2,          // a Field HQ of the player's faction at this armour shuts the site
    relightAt: 0.5,       // and relights it at this
    darkMend: 0.004,      // share of its armour a shut Field HQ mends per second
    reliefReach: 4200,    // how far a field's regiment goes to retake a fallen neighbour
    reliefMuster: 8,      // the regiment it musters for that
    reliefHold: 4,        // under this many left, it falls back and musters again
  },

  // The enemy's master AI (sim/systems/master.js): it sends roving gangs and a base's raid party
  // at the same target so both arrive together, and its mobile HQ to take a shut or neutral field.
  master: {
    enabled: true,
    firstRaid: 240,       // seconds before the first raid
    raidEvery: 210,
    counterDelay: 90,     // a captured field is raided this long after it falls
    reach: 4200,          // how far a gang or a base's party travels to a target
    raidFor: 90,          // seconds a raid stays once it has arrived
    partyShare: 0.5,      // share of a base's garrison that leaves with a raid
    breachRange: 330,     // the enemy mobile HQ this near a shut Field HQ
    breachTime: 8,        // for this long takes the site
  },

  // Supply lines (sim/line.js): relay posts linked by hand carry metal and energy between the
  // stores they plug into, each link up to a cap; a store with a higher priority is served first.
  line: {
    maxLink: 700,         // longest link
    capMetal: 6,          // per second through a Mk 1 link
    capEnergy: 60,
    mk2: 2.5,             // a Mk 2 link carries this many times as much
    mk2Cost: 150,         // metal
    fieldKeep: 0.5,       // share of its store a field keeps for itself
    towerReach: 220,      // a tower this near a post draws on the line
  },

  // The camp (sim/systems/camp.js): the structures a deployed HQ raises round itself from the
  // camp plan, rebuilds when lost and reclaims when it packs up.
  camp: {
    buildPower: 130,
    refund: 0.8,          // share of a structure's metal that packing gives back
    max: 8,               // structures in a plan
    reach: 300,           // how far from the HQ a plan may place one
  },

  // Wrecks (sim/wrecks.js): what is destroyed leaves a share of its metal on the ground, for
  // whoever reclaims it.
  wreck: {
    share: 0.6,           // of the metal it cost
    rate: 0.15,           // metal a second for each point of a builder's build power
    reach: 60,            // how near a builder stands to a wreck
    lasts: 600,           // seconds before it rusts away
    autoBelow: 0.98,      // a standing order reclaims only while its store is under this share
  },

  // The army of a deployed HQ, run by the stand-in for ImpAI (sim/systems/army.js).
  army: {
    ai: true,
    muster: 6,            // it attacks with this many formed up
    reach: 1700,          // how far from the HQ it looks for something to attack
    retreatFuel: 0.25,    // a unit under this goes back to the HQ to refill
    retreatArmour: 0.35,
    pullBack: 0.34,       // with this share of the attack left, everyone pulls back
  },

  // Set back, never beaten (sim/systems/objectives.js): a lost Commander or HQ comes back at
  // the home city.
  war: {
    respawn: 10,
    cityStorage: 3000,    // metal, and energy, the home city banks
  },

  terrain: {
    slowSpeed: 0.55,    // speed through forest and over a ford
  },

  // One side-wide stock of metal and energy. How much it holds is the sum of the `storage` of
  // the side's living units (data/units.js): the Commander's and the mobile HQ's.
  economy: {
    startMetal: 1000,
    startEnergy: 1000,
    cityIncome: 0.5,    // metal each held city makes, into its own store
    cityEnergy: 30,     // and energy
  },

  // The mobile HQ: a transport on wheels that unfolds into a base.
  hq: {
    deployTime: 5,        // transport mode to base mode
    packTime: 30,         // base mode back to transport mode
    metalIncome: 5,       // in base mode only
    energyIncome: 100,    // in every mode
    driveEnergy: 50,      // used while it is actually moving
    bayPower: 200,        // build speed of each bay; seconds to build = a unit's buildTime / this
    capacity: 24,         // cargo slots; a unit takes its type's `cargo`
    boardEvery: 0.25,     // seconds between two units boarding or leaving
    unloadReach: 130,     // how near the HQ comes to the middle of an unload circle
    turretPower: 0.4,     // multiplies the turrets' damage in data/units.js, which is the game's own:
                          // at 1 the HQ clears the demo's packs with nobody getting out
    needsCommander: false,  // true: command range holds the HQ as it does any unit
    cargoDiesWithIt: true,  // false: its cargo is thrown clear when it is destroyed
  },

  // The player sees enemies only near their own units and base.
  fog: {
    enabled: true,
    baseSightPad: 140,  // a base sees this far past its area
  },

  // The wild packs.
  ai: {
    thinkEvery: 0.4,
    waitMin: 2.5,       // pause at a waypoint
    waitMax: 6,
    forgetAfter: 4,     // seconds without a target before a pack goes back to roaming
  },

  view: {
    zoomMin: 0.35,
    zoomMax: 2.2,
    panSpeed: 900,      // keyboard pan, screen pixels per second
    spacing: 42,        // gap between formation slots
  },
};

// What the Tuning panel offers: a path into `config`, its range, and a label.
export const tweakables = [
  { path: 'command.range', min: 300, max: 3000, step: 50, label: 'Command range: Commander' },
  { path: 'command.fieldHqRange', min: 0, max: 3000, step: 50, label: 'Command range: Field HQ' },
  { path: 'supply.radius', min: 0, max: 600, step: 10, label: 'Supply area: Commander, HQ' },
  { path: 'supply.deployedFactor', min: 1, max: 4, step: 0.25, label: 'Supply area: deployed HQ ×' },
  { path: 'supply.recharge', min: 0, max: 40, step: 1, label: 'Supply: fuel per second' },
  { path: 'supply.repair', min: 0, max: 0.1, step: 0.005, label: 'Supply: repair, share per second' },
  { path: 'supply.repairMetal', min: 0, max: 1, step: 0.05, label: 'Supply: metal per armour point' },
  { path: 'supply.areaStorage', min: 0, max: 3000, step: 100, label: 'Field store: metal, energy' },
  { path: 'fuelScale.move', min: 0, max: 4, step: 0.1, label: 'Fuel use: moving ×' },
  { path: 'fuelScale.shot', min: 0, max: 4, step: 0.1, label: 'Fuel use: firing ×' },
  { path: 'hq.deployTime', min: 0, max: 30, step: 1, label: 'HQ: seconds to deploy' },
  { path: 'hq.packTime', min: 0, max: 60, step: 1, label: 'HQ: seconds to pack' },
  { path: 'hq.metalIncome', min: 0, max: 30, step: 1, label: 'HQ: metal in base mode' },
  { path: 'hq.energyIncome', min: 0, max: 400, step: 10, label: 'HQ: energy' },
  { path: 'hq.driveEnergy', min: 0, max: 200, step: 10, label: 'HQ: energy used driving' },
  { path: 'hq.bayPower', min: 50, max: 1000, step: 25, label: 'HQ: bay build speed' },
  { path: 'hq.turretPower', min: 0, max: 2, step: 0.05, label: 'HQ: turret damage ×' },
  { path: 'hq.capacity', min: 4, max: 60, step: 1, label: 'HQ: cargo slots' },
  { path: 'field.mexIncome', min: 0, max: 10, step: 0.5, label: 'Extractor: metal' },
  { path: 'field.mexEnergy', min: 0, max: 40, step: 1, label: 'Extractor: energy needed' },
  { path: 'field.solarEnergy', min: 0, max: 100, step: 1, label: 'Solar: energy made' },
  { path: 'enemy.defencePower', min: 0, max: 2, step: 0.05, label: 'Enemy defences: damage ×' },
  { path: 'terrain.slowSpeed', min: 0.1, max: 1, step: 0.05, label: 'Speed in forest, fords' },
  { path: 'build.range', min: 30, max: 200, step: 5, label: 'Build range' },
  { path: 'site.regiment', min: 0, max: 12, step: 1, label: 'Field: regiment size' },
  { path: 'site.floor', min: 0, max: 1, step: 0.05, label: 'Field bay: spends above this share' },
  { path: 'master.raidEvery', min: 30, max: 600, step: 10, label: 'Enemy: seconds between raids' },
  { path: 'master.counterDelay', min: 0, max: 300, step: 10, label: 'Enemy: counter-attack after' },
  { path: 'line.capMetal', min: 1, max: 30, step: 1, label: 'Line: metal per second, Mk 1' },
  { path: 'line.capEnergy', min: 10, max: 300, step: 10, label: 'Line: energy per second, Mk 1' },
  { path: 'line.maxLink', min: 200, max: 1500, step: 50, label: 'Line: longest link' },
  { path: 'army.muster', min: 2, max: 16, step: 1, label: 'Army AI: attacks with' },
  { path: 'wreck.share', min: 0, max: 1, step: 0.05, label: 'Wreck: share of the metal' },
  { path: 'wreck.lasts', min: 30, max: 3600, step: 30, label: 'Wreck: seconds before it rusts away' },
];

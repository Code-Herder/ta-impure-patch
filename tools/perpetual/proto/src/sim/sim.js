// One step of the game: every system once, in this order. A rule is one file under systems/;
// to try the game without a rule, comment its line out here.

import { aiSystem } from './systems/ai.js';
import { leashSystem } from './systems/leash.js';
import { movementSystem } from './systems/movement.js';
import { combatSystem } from './systems/combat.js';
import { hqSystem } from './systems/hq.js';
import { buildSystem } from './systems/build.js';
import { baysSystem } from './systems/bays.js';
import { economySystem } from './systems/economy.js';
import { fuelSystem } from './systems/fuel.js';
import { supplySystem } from './supply.js';
import { visionSystem } from './systems/vision.js';
import { fieldSystem } from './field.js';
import { cleanupSystem, objectivesSystem } from './systems/objectives.js';
import { masterSystem } from './systems/master.js';
import { armySystem } from './systems/army.js';
import { campSystem } from './systems/camp.js';
import { mendSystem } from './systems/mend.js';
import { siteSystem } from './site.js';
import { lineSystem } from './line.js';
import { layoutSystem } from './layout.js';
import { reclaimSystem } from './wrecks.js';

export const systems = [
  masterSystem,       // the enemy's master AI: raids, counter-attacks, its mobile HQ
  armySystem,         // the army of a deployed HQ, under its own AI
  aiSystem,           // packs choose their orders: wild gangs, regiments, guards
  leashSystem,        // who is inside the Commander's range
  movementSystem,     // walk, held at the range's edge
  visionSystem,       // what the player sees
  combatSystem,       // shoot, fly the shots, apply damage
  hqSystem,           // the mobile HQ: modes, loading, unloading
  campSystem,         // a deployed HQ raises its camp, and reclaims it when it packs
  buildSystem,        // builders raise structures
  mendSystem,         // builders repair, and work their standing orders
  reclaimSystem,      // builders take the metal of wrecks; old wrecks rust away
  baysSystem,         // the HQ's bays build units
  layoutSystem,       // what was destroyed leaves its place to be rebuilt
  fieldSystem,        // a metal field changes hands when its HQ falls
  siteSystem,         // a held field runs itself: bay, builders, regiment, retaking a neighbour
  economySystem,      // metal and energy: storage, income, use
  supplySystem,       // supply areas: stores share where they touch, and feed units inside
  lineSystem,         // supply lines carry between the stores they plug into
  fuelSystem,         // units outside every supply area spend their fuel
  objectivesSystem,   // tick objectives, decide won or lost
  cleanupSystem,      // drop the dead
];

export function step(world, dt) {
  world.time += dt;
  for (const system of systems) system(world, dt);
}

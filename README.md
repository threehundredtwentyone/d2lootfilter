# d2lootfilter

A loot filter for **Diablo II: Lord of Destruction** 1.10f, 1.13c and 1.14d.
Edit [item.filter](doc/ENG/item.filter) to decide what appears on the ground,
how items look in your inventory and which drops trigger a chat notification.

Get the [latest build](https://github.com/threehundredtwentyone/d2lootfilter/releases/tag/latest)
and follow the [installation steps](#installing). On supported 1.13c clients,
you can switch between three loot display modes, save settings per character
and filter vendor offers. See the [German test guide](Testanleitung.md) for in-game checks.

> Back up your saves and filter files before testing. An experimental build
> can crash or hide a drop you wanted to keep.

## Quick links

- [Features](#features) · [Conditions added in this fork](#conditions-and-actions-added-in-this-fork) · [Installing](#installing)
- [Display controls](#display-controls) · [D2GL compatibility](#d2gl-compatibility) · [Profiles and includes](#reloading-profiles-and-includes) · [Character settings](#character-settings)
- [Filter syntax](#basic-syntax) · [Operators](#operators) · [Conditions](#conditions) · [Item modes](#item-modes)
- [Location, sockets and crafting](#location-larzuk-sockets-and-craft-level) · [Vendor filters](#vendor-filters) · [Live inventory filters](#live-inventory-filters)
- [Stats](#stats) · [Actions](#actions) · [Styles](#styles) · [Settings](#settings) · [Hidden drop sounds](#hidden-drop-sounds)
- [In-game commands](#in-game-commands) · [Character cleanup](#cleaning-up-missing-characters) · [Build and test](#build-and-test) · [Credits](#credits)

### Features

* Show or hide items by type, rarity, sockets, stats, character level and difficulty.
* Switch profiles in game. Use `Include` to share rules across profiles. An invalid reload keeps the last working filter active.
* On supported 1.13c clients, cycle through **Off → Filtered → All** with the game's Show Items key. Each character keeps a separate profile, filter level, ping level and display mode.
* Keep object names, inventory and skill tooltips, and monster health bars visible with persistent ground labels and [D2GL HD text](#d2gl-compatibility) on 1.13c.
* Highlight shop offers by merchant, purchase price or available gold on 1.13c. Preview Larzuk sockets and the projected crafted item level in tooltips.
* Show supplies when you have room for them and display the remaining capacity of stacks, tomes and belt columns.
* Customize item names, descriptions, borders, background colors and minimap icons.
* Add [inventory borders](#inventory-borders) to items in your backpack, vendor stock, stash and Horadric Cube. Choose the outline and background colors separately.
* Set chat notifications by ping level. On 1.13c, choose separately whether hidden items make a drop sound. Hidden drops keep their normal sounds by default.
* Reload rules in game with `/reload`. The plugin reports parsing errors in game and writes them to `d2lootfilter-errors.log` when the game directory is writable.

The same rule can change an item's appearance on the ground and in your inventory and announce the drop in chat.

![image](https://user-images.githubusercontent.com/1458109/114068726-33ed1f00-986c-11eb-8cca-686efb629e8e.png)

Use `/debug` to see which rules matched an item. Inventory background colors can help you spot charms to replace.

![image](https://user-images.githubusercontent.com/1458109/114068812-4cf5d000-986c-11eb-9795-fd7e1d6a8683.png)

### Conditions and actions added in this fork

This fork extends [dschu012/d2lootfilter](https://github.com/dschu012/d2lootfilter/tree/69f8f1b52250e4f427ba9cbece3ee5f7e927e4a3).
Use these conditions to select items. The corresponding placeholders work in
both `SetName` and `SetDescription`.

| Condition | Action placeholder | Value |
| --- | --- | --- |
| `Quantity` | `{Quantity}` | Number of units in the item being evaluated. |
| `MaxQuantity` | `{MaxQuantity}` | Maximum stack size for that item, including bonuses. |
| `InventoryQuantity` | `{InventoryQuantity}` | Total units in matching backpack stacks, matching belt columns for potions, or corresponding tomes for scrolls. |
| `InventoryMaxQuantity` | `{InventoryMaxQuantity}` | Combined capacity of those stacks, columns or tomes. |
| `Location` | `{Location}` | Ground, inventory, stash, cube, vendor or another [item location](#location-larzuk-sockets-and-craft-level). |
| `LarzukSockets` | `{LarzukSockets}` | Guaranteed socket count. The placeholder shows `1-2` for a random outcome. |
| `CraftLevel` | `{CraftLevel}` | Predicted item level after crafting. |
| `BuyPrice` | `{BuyPrice}` | Price of one purchase from the current vendor (1.13c). |
| `Affordable` | `{Affordable}` | Whether carried and personal stash gold cover the price (1.13c). |
| `VendorName` | `{VendorName}` | Name of the current merchant (1.13c). |

This rule shows the stack count in the item name and the inventory totals in the tooltip.

```text
Show
    MaxQuantity > 0
    SetName {Name} [{Quantity}/{MaxQuantity}]
    SetDescription {Description}{Newline}Inventory {InventoryQuantity}/{InventoryMaxQuantity}
```

See [live inventory filters](#live-inventory-filters) for belt and tome examples.

### Installing

1. Close the game and back up your existing DLL, filter and settings.
2. Download [d2lootfilter.dll](https://github.com/threehundredtwentyone/d2lootfilter/releases/download/latest/d2lootfilter.dll)
   from this fork's [latest release](https://github.com/threehundredtwentyone/d2lootfilter/releases/tag/latest).
3. Copy `d2lootfilter.dll` to the directory used by your loader. Keep your
   current `item.filter` and `d2lootfilter.ini`. For a new installation,
   download the [sample item.filter](https://github.com/threehundredtwentyone/d2lootfilter/releases/download/latest/item.filter).
4. To try the examples, copy the [profiles directory](doc/ENG/profiles) next to the file
   configured by `Path`. If that file has a different name, update the final
   `Include` in each example.
5. Enable the DLL in your loader and start a game. Use `/profile` to check
   the active filter and `/reload` after editing it.

| Loader | DLL location | Configuration |
| --- | --- | --- |
| PlugY | PlugY directory | Add `d2lootfilter.dll` to `DllToLoad` in `PlugY.ini`. |
| BaseMod | Diablo II directory containing `BaseMod.ini` | In `[ExtraDll2]`, set `LoadDll2=d2lootfilter.dll` and `Enabled=1`. |

### Example profiles

| Command | What to look for |
| --- | --- |
| [`/profile farming`](doc/ENG/profiles/farming.filter) | Item levels on rare and unique items. |
| [`/profile properties`](doc/ENG/profiles/properties.filter) | Item location, predicted Larzuk sockets and crafted levels on magic amulets. |
| [`/profile vendor`](doc/ENG/profiles/vendor.filter) | Green or red prices based on available gold at the current shop (1.13c). |
| `/profile default` | Return to your base filter. |

### Basic Syntax

The filter reads `Show` and `Hide` blocks from top to bottom. A block matches when **all its conditions** are true. `Show` keeps the item visible and `Hide` hides it. Processing stops at the first match unless the block uses `Continue`. In that case the last matching block decides visibility. See the [sample filter](doc/ENG/item.filter).

```
# hides all inferior items
Hide
    Rarity Inferior

# append the rune number to all runes
Show
    Class Rune
    SetName {Name} {Red}{Rune Number}
Continue

# Keep the rune number and announce Vex or higher.
Show
    Rune >= Vex
    ChatNotify True
    MinimapIcon Purple
```

### Operators

Omitting the operator implies `=`. For example, `Difficulty hell` and `Difficulty = Hell` select the same difficulty.

| Operator | Description |
|-|-|
| `=` | Equals |
| `!=` | Not Equals |
| `<` | Less Than |
| `<=` | Less Than Equals |
| `>` | Greater Than |
| `>=` | Greater Than Equals |
| `in X-Y` | Between values X and Y |

### Conditions

* `,` essentially works as an `or` operator. i.e. `Type Swirling Crystal, Dimensional Shard` would match either item.

| Name | Valid Values |
|-|-|
| Type `<Operator> <Value>` | Name of item in `strings.txt` lookup from `weapons.txt`, `armor.txt`, or `misc.txt` . i.e. `Swirling Crystal`. For 1.13c and 1.14d these can be found [here](doc/ENG/Types.md). |
| Code `<Operator> <Value>` | 3 character item code found in `weapons.txt`, `armor.txt`, or `misc.txt`. For 1.13c and 1.14d these can be found [here](doc/ENG/Types.md). |
| Class `<Operator> <Value>` | ItemType column from `itemtypes.txt`. For 1.13c and 1.14d these can be found [here](doc/ENG/Class.md). |
| Ethereal `<Boolean>` | Boolean True or False |
| Rarity `<Rarity>` | Inferior, Normal, Superior, Magic, Set, Rare, Unique, Crafted |
| Runeword `<Boolean>` | Whether the item already has a completed runeword. |
| Prefix `<Operator> <Value>` | Prefix ID from `magicprefix.txt` (todo... human readable name) |
| Suffix `<Operator> <Value>` | Suffix ID from `magicsuffix.txt` (todo... human readable name) |
| ItemLevel `<Operator> <Value>` | Number |
| Quality `<Operator> <Quality>` | Normal, Exceptional, Elite |
| CharacterLevel `<Operator> <Value>` | Number |
| Difficulty `<Operator> <Value>` | Normal (0), Nightmare (1), Hell (2). Names are case-insensitive, e.g. `Difficulty >= nightmare` or `Difficulty Normal, Hell`. |
| Rune `<Operator> <Value>` | Rune Name or Number. For 1.13c and 1.14d these can be found [here](doc/ENG/Runes.md). |
| Id `<Operator> <Value>` | Unique or Set ID from `sets.txt` or `uniques.txt` |
| Gold `<Operator> <Value>` | Gold value |
| Defense `<Operator> <Value>` | Defense |
| Price `<Operator> <Value>` | Price when vendoring item |
| BuyPrice `<Operator> <Number>` | Cost of one purchase from the current vendor. |
| Affordable `<Boolean>` | Whether carried gold plus personal stash gold covers that cost. |
| VendorName `<Name>` | Current merchant, e.g. `VendorName Akara, Drognan`. See [Vendor filters](#vendor-filters). |
| Identified `<Boolean>` | Boolean True or False |
| Armor `<Boolean>` | Boolean True or False. True if item is any armor. |
| Weapon `<Boolean>` | Boolean True or False. True if item is any weapon. |
| Quantity `<Operator> <Number>` | Current stack count, e.g. `Quantity >= 10` |
| MaxQuantity `<Operator> <Number>` | Stack capacity including bonuses, capped at 511. Zero for non-stackable items. |
| InventoryQuantity `<Operator> <Number>` | Count in matching backpack stacks, [belt columns](#belt-potions) for potions or [tomes](#scrolls-and-tomes) for scrolls. |
| InventoryMaxQuantity `<Operator> <Number>` | Capacity of the same stacks, belt columns or tomes. Empty belt columns and unused backpack slots are excluded. |
| Mode `<Operator> <Number>` | Current state of the item being evaluated. See [Item modes](#item-modes). |
| Location `<Name>` | Current item location, e.g. `Location Ground, Inventory`. |
| Sockets `<Operator> <Number>` | Number of existing sockets |
| LarzukSockets `<Operator> <Number>` | Guaranteed sockets from the quest. Zero if ineligible or unknown. |
| CraftLevel `<Operator> <Number>` | Predicted crafted item level using the current character. |
| Width `<Operator> <Number>` | Width of item in inventory |
| Height `<Operator> <Number>` | Height of item in inventory |
| Stats `<Expression>` | Expression that evaluates to true or false to filter an item based on stats. More details can be found in [Stats](#Stats) |
| HasWeight `<Expression>` | Expression that evaluates to true or false to filter an item based "Weight" (see [Actions](#Actions)) |


### Item modes

The mode describes the item being filtered, independently of the backpack contents.

| Mode | State |
|---|---|
| 0 | Stored in inventory, cube or stash |
| 1 | Equipped |
| 2 | In the belt |
| 3 | Lying on the ground |
| 4 | On the cursor |
| 5 | Dropping, before landing |
| 6 | Inserted in a socket |

`Mode 3` means `Mode = 3`. Use `Mode 3, 5` to include both falling and landed drops.

### Location, Larzuk sockets and craft level

Use `{Location}`, `{LarzukSockets}` and `{CraftLevel}` in either `SetName` or
`SetDescription`. To try all three, copy [properties.filter](doc/ENG/profiles/properties.filter)
into the `profiles` directory beside `item.filter` and enter `/profile properties`.
The example continues into the base filter. If your file has a different
name, adjust the final Include. Switch back with `/profile default` or your
previous profile name.

**Location** tracks the item itself, regardless of which panel is open.
`Ground` includes drops in flight and on the ground. Use `Mode` to distinguish
these. `Inventory`, `Cube` and `Stash` distinguish storage pages.
`Vendor` matches items flagged as shop stock, including while your own
inventory is visible. Other values are `Equipped`, `Belt`, `Cursor`, `Socket`
and `Unknown`. The latter covers unrecognized storage pages.

```text
Show
    Location Vendor
    SetName {Gold}[Shop] {Name}
    SetDescription {Description}{Newline}Location: {Location}
    Continue
```

**LarzukSockets** reads the base item and item type limits for item levels
1–25, 26–40 and 41+. Already socketed items, runewords and unsocketable
items return 0. Inferior, normal and superior items receive the maximum.
Eligible rare, crafted, set and unique items receive one. For a magic item
that can receive either one or two, the condition uses the guaranteed
minimum of 1 and the token displays `1-2`. This predicts the quest outcome
independently of quest availability.

```text
Show
    Location Ground
    Code crs
    Rarity Normal, Superior
    LarzukSockets 4
    SetName {Name} [Larzuk: {LarzukSockets}]
```

**CraftLevel** adds `floor(character level / 2)` and `floor(item level / 2)`.
The result is the projected item level, independent of recipe eligibility
and affix rolls. Use `Code` and `Rarity` to select valid inputs. Missing player
or level data yields 0. Level changes update matching items, including
previously hidden drops.

```text
Show
    Code amu
    Rarity Magic
    CraftLevel >= 90
    SetDescription {Description}{Newline}Craft level: {CraftLevel}
```

### Vendor filters

On a verified 1.13c client these conditions match shop stock only. They
work independently of `Location Vendor`. For example, highlight offers at
Akara or Drognan that cost at most 25,000 gold and fit your budget.

```text
Show
    VendorName Akara, Drognan
    BuyPrice <= 25000
    Affordable True
    SetName {Green}[{BuyPrice}] {Name}
    SetDescription {Description}{Newline}{VendorName} | Affordable: {Affordable}
```

- `BuyPrice` uses the game's purchase calculation for the active merchant,
  difficulty, quest flags and trade or gamble mode. `Price` keeps its
  original selling-price behavior.
- `Affordable True` includes exact payment. The check uses gold on the
  character and in the personal stash. It ignores separate PlugY shared
  gold, free inventory space and equipment requirements.
- `VendorName` accepts the English names Akara, Charsi, Gheed, Drognan,
  Elzix, Fara, Lysander, Alkor, Asheara, Hratli, Ormus, Halbu, Jamella,
  Anya, Larzuk and Malah. Names can be quoted or comma-separated.

All three tokens work in names and descriptions. A missing value prints
`-` and fails the corresponding condition, including `Affordable False`
and negative comparisons. Moving an item to the backpack clears its offer.

Copy [vendor.filter](doc/ENG/profiles/vendor.filter) into `profiles` next to
`item.filter` and enter `/profile vendor`. The sample colors purchase prices
green or red and shows the merchant and affordability in the tooltip.
Other items follow the included base filter. Adjust the Include for a
different base filename. Return with `/profile default` or your previous profile.

### Live inventory filters

Inventory filters work without a mode condition. Place this example before
other key rules. It shows keys for non-Assassins carrying fewer than 12 keys.
Picking up the twelfth key hides keys already on the ground. Using one brings
them back into view without `/reload`.

```text
Show
    Type Key
    PlayerClass != Assassin
    InventoryQuantity < 12

Hide
    Type Key
```

Use `/stackcheck` to see the number of inventory checks, current totals,
the last matching rule line and visibility flags for up to three keys, scrolls or potions on the ground.
At 12 keys the example should report `Hide | NoDraw true | LOS false`. When
showing a key again, the game determines line of sight. A key out of sight may
still report `LOS false`. Backpack updates are grouped on the next UI or player
frame, with a 100 ms fallback for changes without an item event. An unchanged
backpack skips the full traversal of live items.
This command does not reload the filter. Debug mode forces hidden items to be visible.

For ordinary stacks, backpack totals include all stacks of the same base item, including the evaluated
stack if it is in the backpack. They exclude equipment, belt, cube, stash and
cursor. Both totals are zero if there is no matching stack. Matching base items
are not necessarily interchangeable.

#### Belt potions

For potions, `InventoryQuantity` counts matching potions in belt columns whose
bottom slot holds the same potion family. `InventoryMaxQuantity` adds the empty
slots in those columns. Empty columns are reserved. Other items occupying slots
do not count as free space. Potions in the backpack are ignored.

All healing grades share a family, as do all mana grades and both rejuvenation
grades. Stamina, antidote and thawing potions each have their own family.
Capacity uses standard Diablo II belt sizes. A column with three healing
potions and one free slot gives 3/4. Without a matching column both values
are zero. Consuming the last potion therefore hides that family.

Place this block before your other potion rules. When there is room, later
rules still determine which grades are shown. Both values also work in
`SetName` and `SetDescription`.

```text
Hide
    Code hp1, hp2, hp3, hp4, hp5, mp1, mp2, mp3, mp4, mp5, rvs, rvl, vps, yps, wms
    InventoryQuantity >= InventoryMaxQuantity
```

#### Scrolls and tomes

For a Town Portal scroll (`tsc`), inventory conditions and placeholders use the
contents and capacities of all Town Portal tomes (`tbk`) in the backpack.
An Identify scroll (`isc`) uses Identify tomes (`ibk`) only. Loose scrolls do
not count. `Quantity` and `MaxQuantity` still refer to the item itself.

Put these rules before other scroll rules to show each scroll only when at
least one matching tome has room. With no tome the comparison is 0 < 0, so
the scroll is hidden. An empty tome has capacity and accepts scrolls.

```text
Show
    Code tsc, isc
    InventoryQuantity < InventoryMaxQuantity
    SetName {Name} [{InventoryQuantity}/{InventoryMaxQuantity}]

Hide
    Code tsc, isc
```

#### Ordinary stacks

To display both the individual stack and the backpack total, use this separate example.

```text
Show
    MaxQuantity > 0
    SetName {Name} [{Quantity}/{MaxQuantity}]
    SetDescription {Description}{Newline}Bag {InventoryQuantity}/{InventoryMaxQuantity}
```

### Stats

Use double quotes around the keywords listed in [Stats](doc/ENG/Stats.md) and [Skills](doc/ENG/Skills.md).
The following condition matches items with positive fire, cold, lightning and poison resistance and a bonus to life.

```text
Stats "All Resist" > 0 and "Life" > 0
```

| Functions | Description |
|-|-|
| `Stat` | Use other stats that are not in [Stats](doc/ENG/Stats.md). 2 arg function. The first arg is the stat id from `itemcoststats.txt`. The second arg is optional layer (used for skill stats). Returns the unsigned value of the stat. |
| `ChargedSkill` | Check the skill level of a charged skill. i.e. `ChargedSkill(54) > 0` will check if an item has charges of teleport |
| `ClassSkill` | Check if an item has a certain class skill. i.e. `ClassSkill(1) > 0` will check if an item has +To All Sorc skills. |
| `TabSkill` | Check if an item has a certain tab skill. i.e. `TabSkill(34) > 0` will check if an item has +To to Warcries skills. |
| `Class` | Check if an item is a certain type/class. 1 arg function of the class from `itemtypes.txt`. |
| `Min` | varargs. returns the minimum (non-zero, exclude stats that don't exist) value from a list |
| `MinIn` | varargs. returns the minimum (including zeros, i.e. stats that don't exist on the item) value from a list |
| `Max` | varargs. returns the maximum (non-zero, exclude stats that don't exist) value from a list |

e.x. `Max(Stat(39), Stat(43), Stat(41), Stat(45)) > 0` can be used to filter the existance of any resistance and `MinIn(Stat(39), Stat(43), Stat(41), Stat(45)) > 0` for all resistances

### Actions

Use `SetName {Name} [{Quantity}/{MaxQuantity}]` for one stack and
`SetDescription {Description}{Newline}Bag {InventoryQuantity}/{InventoryMaxQuantity}`
for backpack totals. All four placeholders work in either action.

* Name and Description can use the following color tokens. `{White}`, `{Red}`, `{Green}`, `{Blue}`, `{Gold}`, `{Gray}`, `{Black}`, `{Tan}`, `{Orange}`, `{Yellow}`, `{Purple}`, `{Dark Green}`.
* Use `{Price}` for the selling price, `{Sockets}` for the existing socket count and `{Item Level}` for the current item level. See the [placeholder table](#conditions-and-actions-added-in-this-fork) for inventory, crafting and shop values.

| Name | Valid Values |
|-|-|
| SetStyle `<Value>` | Sets the styling for an item. A style is a group of actions that will be applied. See [Styles](#Styles). |
| SetName `<Value>` | Sets the name for an item. Special token `{Name}` is the base name for the item. When using continue it will append from the previous condition block. |
| SetDescription `<Value>` | Sets the description for an item.  Use `{Description}` to preserve the original tooltip or text from an earlier matching block with `Continue`. |
| SetBackgroundColor `<Value>` | Fills the ground label behind the item name. Use a color name or hexadecimal palette index. |
| SetInventoryColor `<Value>` | Colors the item's inventory cell. Use a color name or hexadecimal palette index. |
| SetInventoryBorderColor `<Value>` | Draws a one-pixel outline around the whole item in the inventory, vendor stock, stash or cube. Use a color name or hexadecimal palette index. |
| SetBorderColor `<Value>` | Outlines the ground label. Use a color name or hexadecimal palette index. |
| ChatNotify `<Boolean>` | Notify when the item drops in chat. True or False |
| MinimapIcon `<Value>` | Sets the color of the item on your minimap when on the ground. Value is a pallette index color. |
| Weight `<Expression>` | Add's a "Weight" to an item. Let's you filter items based on combination of stats. (i.e. `Weight "Barbarian +%d to Warcries" * 100` would make a Warcry weapon w/ +3 warcry's have a weight of 300 while a +2 would have 200). All weights are added together and then can be filtered on w/ `HasWeight` |

#### Inventory borders

`SetInventoryBorderColor` draws a single outline around the entire item,
even when it occupies several slots. The line is one pixel wide at the
game's internal resolution. Use a color name such as `Red` or a palette
index from `0x00` to `0xFF`. Existing filters keep their current appearance.

The following rules give healing potions a red outline and mana potions a
blue outline. Place them before the first matching rule that stops processing.
`Continue` lets later rules apply their usual names and visibility settings.
To show the outlines only in shops, change both `Location` lines to
`Location Vendor`.

```text
Show
    Class Healing Potion
    Location Inventory, Vendor, Stash, Cube
    SetInventoryBorderColor Red
    Continue

Show
    Class Mana Potion
    Location Inventory, Vendor, Stash, Cube
    SetInventoryBorderColor Blue
    Continue
```

Add `SetInventoryColor` to change the background too. `SetBorderColor`
controls the ground label independently. Save the filter and enter
`/reload` in game to apply changes.

### Styles

Lets you apply a group of actions to an item. i.e.

```
Style Tier 1 Items
    SetName {Purple}T1 {Name}
    ChatNotify True
    MinimapIcon Purple
    SetInventoryColor Purple

Show
    Type Diadem
    Rarity Unique
    SetStyle Tier 1 Items

Show
    Type Unearthed Wand
    Rarity Unique
    SetStyle Tier 1 Items
```

will apply all of the `Tier 1 Items` styles to the items.

### Reloading, profiles and includes

Use `/reload` or **Ctrl+R** to reload the current profile. A successful reload
updates existing drops without repeating chat alerts. The filter checks settings,
rules, styles, expressions and all included files before changing the active
configuration. A missing file, an unknown variable, a duplicate style or a
malformed rule rejects the whole change. The previous profile remains active.
If neither the saved profile nor the base filter loads, loot remains unfiltered.
Correct the reported error and select the profile again. The game reports errors on screen and
logs them to `d2lootfilter-errors.log` if the directory is writable.

A profile is a separate filter file in a `profiles` directory beside the file
specified by `Path`. Copy [farming.filter](doc/ENG/profiles/farming.filter) into
that directory and enter `/profile farming`. The example adds an item level
to rare and unique names before applying the regular filter. Adapt the include
if your base file has a different name. Profile names allow 1–64 ASCII letters,
digits, underscores or hyphens. Use `/profile` to check the active profile.
`/profile default` restores the file specified by `Path` and remembers that
choice for this character. Profile selection works even with `AltToggle=0`.
Profile files remain shared. Changing a level re-evaluates existing drops
without repeating alerts. If a level cannot be saved, the previous value
remains active.

If a saved profile is missing or invalid on startup or character switch,
the filter tries the base file without overwriting the saved profile name.
After repairing the file, select it again with `/profile <name>`.

```text
Show
    Rarity Rare, Unique
    SetName {Name} [ilvl {Item Level}]
    Continue

Include "../item.filter"
```

- Place `Include` between complete blocks. Paths are relative to the file
  containing the directive. Double quotes are optional. Included rules run
  in place, so an earlier matching rule without `Continue` still stops evaluation.
- Styles are shared across files. Each name and the global `PlayHiddenDrops`
  setting may be defined once. Include cycles and recursive styles are errors.
  The reader accepts up to 16 nested files including the root and 200,000 total lines.
- With includes, `/debug` shows rule numbers in expanded file order.
  `/test <number>` reports the source file and its original line for that rule.
  Without includes, rule numbers remain the physical line numbers.

### Display controls

On supported 1.13c clients, open **Options → Configure Controls → Show Items**.
Assign either or both keyboard slots and accept the changes. The filter
reads the current character's bindings directly, without a reload. Keep
left Alt in one slot if you still want to use it. Clearing both slots
unbinds the toggle. If the binding table cannot be verified on a modified
client, the toggle retains its previous left Alt shortcut.

Tap and release either bound key to cycle between filtered ground labels,
all ground labels and normal hover-only display. Both keys share one cycle.
With only the inventory open, you can still change modes and see the selected
labels on the left while inspecting items on the right.
Labels pause for vendors, the stash and other panels, or if the client's
inventory flag cannot be verified. AltGr and keyboard shortcuts do not advance
the cycle. When no ground label is under the cursor, both toggle modes
preserve the current world target so you can still see names on chests,
doors and exits. A hovered loot label takes priority. Verify both item
pickup and object interaction in game.

Escape suspends labels so the game can close a panel or open the game menu
on the first press. The selected mode resumes after the menu closes. Focus
changes and temporary reveals also leave the selection intact.

To restore the game's usual hold behavior, set `AltToggle=0` under `[Setting]`
and run `/reload`. Clients without the verified 1.13c layout retain that behavior.
Holding **End** remains an optional shortcut to reveal hidden drops temporarily.
If the same key is bound to Show Items, the toggle takes priority.
Neither option changes debug mode, chat or drop sound rules.

### D2GL compatibility

The same filter DLL works with and without D2GL. On supported **1.13c**
clients the filter detects the loaded [Project Diablo 2 D2GL wrapper](https://github.com/Project-Diablo-2/d2gl)
automatically. Load the filter once through your usual loader. With PlugY,
keep a single entry in `DllToLoad` and leave the filter out of D2GL's DLL lists.
The filter never changes your renderer settings.

The [D2SE 1.13c installation package](https://github.com/threehundredtwentyone/d2gl/releases/tag/latest)
includes the filter as an optional DLL. After a successful release on
`master`, a separate job asks the D2GL fork to refresh the ZIP. If that
request fails, the filter release is still available. Renew the
`D2GL_DISPATCH_TOKEN` Actions secret if necessary, then rerun the failed
job. It only needs Actions write access to `threehundredtwentyone/d2gl`.

| Setup | What to expect |
| --- | --- |
| D2GL with HD text | In `Filtered` and `All`, hover over either skill button on the bottom bar to see its description. Stash names, inventory tooltips and enemy health bars remain visible. Styled drops use HD text inside the game's clickable label area. |
| D2GL with HD text turned off | The game draws the labels. Switching window modes with **Alt + Enter** preserves the selected display mode with either HD text setting. |
| No D2GL | The existing rendering and keyboard handling stay in place. No graphics plug-ins are required. |

[Inventory borders](#inventory-borders) work with D2GL and DirectDraw.
This example gives healing potions a yellow outline on the ground and
a white outline around a red inventory cell. Place it before any rule
that already finishes processing those potions.

```text
Show
    Class Healing Potion
    SetName {White}HP{Potion Number}
    SetBackgroundColor Red
    SetBorderColor Yellow
    SetInventoryColor Red
    SetInventoryBorderColor White
```

**Tested in single player** with D2SE, LoD 1.13c and PlugY 10.00.
The HD setup used a D2SE-compatible build of [PD2 D2GL](https://github.com/Project-Diablo-2/d2gl/commit/55148de0aec79d487f5bcef1842cfdc3effd2f62),
[SGD2FreeRes](https://github.com/mir-diablo-ii-tools/SlashGaming-Diablo-II-Free-Resolution) 3.0.4.0
and [d2fps](https://github.com/Jarcho/d2-rs) 1.0.2 with an 800 × 600 menu
and 1068 × 600 gameplay. DirectDraw was also tested without D2GL or d2fps.
Short HD labels can sit slightly above and left of center.

The additional drawing support requires a recognized 1.13c client layout and
D2GL's configuration query export. The filter skips unrecognized drawing
calls. This integration does not extend to 1.10f or 1.14d. Other wrappers,
modified clients and multiplayer were not tested.

### Character settings

On supported 1.13c clients, all characters share one `d2lootfilter.state`
file beside `d2lootfilter.ini`. Each character name has its own section.

```ini
[Alex]
DisplayMode=filtered
Profile=farming
FilterLevel=3
PingLevel=0
D2SCreatedUtc=2026-01-07T12:00:00.1230000Z

[Blair]
DisplayMode=all
Profile=default
FilterLevel=1
PingLevel=4
```

The first successful load for a character creates a missing section. The
filter imports that character's old file (for example, `d2lootfilter-Alex.state`)
and uses the INI defaults for missing levels. Existing sections take priority.
Old individual files remain untouched. A legacy global mode in
`d2lootfilter.state` becomes a comment when the file is updated.

On entry, a single message reports the active settings, for example
`Profile: farming | FilterLevel: 3 | PingLevel: 0 | DisplayMode: Filtered`.
If the base filter was loaded as a fallback, the message shows `default`.
Toggling the display still reports only `DisplayMode: Off`,
`DisplayMode: Filtered` or `DisplayMode: All`.

### Reusing a character name

On a local 1.13c game entry the filter asks the client for its save folder
and reads the Windows creation time of the character's `.d2s` file. The first
successful check adds `D2SCreatedUtc` to the existing section without changing
its settings. Subsequent checks use the same section for the same name.

- A newer creation time triggers a reset to `default`, both INI levels and
  `DisplayMode: Off`. The new timestamp and defaults are saved together.
- An older creation time or a last-write time before creation suggests a
  restored copy. The timestamp is updated and the settings are kept.
- An unchanged creation time, an unavailable or empty file, an unverified
  path or a realm session leaves settings alone. No save files are modified.

Timestamps are a heuristic. Files that retain the original creation time can
inherit the previous settings. A replacement with a new creation time can
cause a reset even if it is the same character. Use `/resetfilter` for a
manual reset. A failed state write or invalid base filter leaves the previous
settings intact. Deleting a save alone does not remove any section.

### Cleaning up missing characters

In a local 1.13c game, run `/cleanup` to preview character names whose
`.d2s` files are missing from the **active save folder**. Check the names
carefully if several mods, folders or realms share one state file. A save
stored elsewhere will appear missing here.

Run `/cleanup confirm` in the same game to remove the listed sections from
`d2lootfilter.state`. The filter checks the active save, folder, state and
missing names again. If the preview is stale, run `/cleanup` again.
The active character must have a nonempty local save. Realm games, unknown
paths and file access errors prevent cleanup.

The filter saves the previous state in `d2lootfilter.state.bak` before
replacing the state file. Each cleanup reuses this backup. To undo, close
all game instances and copy the backup over `d2lootfilter.state`. Saves and
old individual settings files remain untouched. An old individual file can
still be imported if its name is used again.

### Settings

On the first successful load the plugin creates `d2lootfilter.ini` if needed. Edit these values in its `[Setting]` section.

| Setting | Description |
|-|-|
| Path | Path to your filter file. Default: `./item.filter` |
| AltToggle | Set to `1` (default) for the three Show Items modes on supported 1.13c clients or `0` for native controls. |
| RevealKey | Decimal Windows virtual-key code. Defaults to `35` (End). Use `0` to disable. |
| FilterLevel | Default for `"Filter Level"` until the character has a saved value. Defaults to `6`. |
| PingLevel | Default for `"Ping Level"` until the character has a saved value. Defaults to `6`. |


#### Hidden drop sounds

**Diablo II 1.13c only.** The default is `PlayHiddenDrops True`. To silence hidden drops, change the line just above the final `Hide` in the [sample filter](doc/ENG/item.filter) to `PlayHiddenDrops False`. In a custom filter, place the setting once anywhere in `item.filter`. It applies to all rules.

| Line in item.filter | Sound for hidden items |
|-|-|
| `PlayHiddenDrops True` | Normal game sounds. Also applies when the setting is omitted. |
| `PlayHiddenDrops False` | Silent. |
| `PlayHiddenDrops "Ping Level" >= 4` | Audible at ping level 4 or higher. |
| `PlayHiddenDrops "Ping Level" = 4` | Audible only at level 4. |

Use `/reload` after editing the file. Changing the ping level with `/pl 4` or `/pinglevel 4` applies the sound setting immediately to subsequent drops. Visible items keep their normal sounds. The setting does not affect item visibility or chat notifications. See the [sound guide](doc/ENG/DropSounds.md) for examples and troubleshooting.

### In Game Commands

The filter has a few in-game commands for changing settings.

| Command | Description |
|-|-|
| `/reload` | Validates and reloads the active profile. |
| `/profile` | Shows the active profile. |
| `/resetfilter` | Restore the four default settings for the current character name. |
| `/cleanup` | Preview characters missing from the active local save folder. |
| `/cleanup confirm` | Back up the shared state and remove the previewed sections. |
| `/profile <name>` | Loads a profile or returns to the base filter with `/profile default`. |
| `/mutedrops` | Toggles muting hidden drops until the next `/reload`, `/pl`, `/pinglevel` or restart. Reports the number muted. 1.13c only. |
| `/stackcheck` | Reports inventory updates and ground key, scroll or potion visibility. See [Live inventory filters](#live-inventory-filters). |
| `/debug` | Toggles debugging. |
| `/test <number>` | Tests a specific rule (by line number) against your currently hovered mouse item. |
| `/filterlevel <number>` or `/fl <number>` | Set the filter level for this character. |
| `/pinglevel <number>` or `/pl <number>` | Set the notification level for this character. |

### Build and test

Install Visual Studio 18 or later (IDE or Build Tools) on Windows with the
MSVC v145 x86/x64 C++ tools and the Windows SDK. From the repository root,
run the same build and regression tests as GitHub Actions.

```bat
tests\run.cmd
```

The script uses `vswhere.exe` from the Visual Studio Installer or `PATH` to
find the C++ tools, including custom installation paths. It builds
`Release\d2lootfilter.dll` with the game directory copy disabled. The tests
simulate game calls and use files under `Release\tests`. To check your own
filter as well, pass its absolute path, e.g. `tests\run.cmd "C:\My Filters\item.filter"`.
See the [test guide](Testanleitung.md) for live gameplay checks.

On `master`, GitHub Actions publishes the DLL from that build only after all
restart scenarios and regression tests pass. A build or test failure leaves
the previous release in place and skips the D2SE package refresh.

To build just the DLL locally, run this in a Visual Studio Developer Command Prompt.

```bat
msbuild d2lootfilter.vcxproj /t:Rebuild /p:Configuration=Release /p:Platform=Win32 /p:PostBuildEventUseInBuild=false
```

### Credits

Special thanks to everyone that has shared their work at [Phrozen-Keep](https://d2mods.info/forum/viewforum.php?f=8) [(Discord)](https://discord.gg/NvfftHY).

To name a few Necrolis, Lectem, Kingpin, whist, Revan, etc...

Thanks to coffin_spirit on Discord for the 1.10f implementation.

+ Swine-Flu for his refactoring/performance enhancements.

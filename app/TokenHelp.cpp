#include "TokenHelp.h"

#include <unordered_map>

namespace eterproto::app {
namespace {

using HelpMap = std::unordered_map<std::string_view, std::string_view>;

// Item anti flags, item flags, wear flags, immunities (items and mobs) and mob race flags. Tokens whose meaning differs
// between servers are left out.
const HelpMap& Common()
{
    static const HelpMap map = {
        { "ANTI_FEMALE", "Female characters can't use it." },
        { "ANTI_MALE", "Male characters can't use it." },
        { "ANTI_MUSA", "Warriors can't use it." },
        { "ANTI_ASSASSIN", "Ninjas can't use it." },
        { "ANTI_SURA", "Suras can't use it." },
        { "ANTI_MUDANG", "Shamans can't use it." },
        { "ANTI_WOLFMAN", "Lycans can't use it." },
        { "ANTI_GET", "Can't be picked up from the ground." },
        { "ANTI_DROP", "Can't be dropped on the ground." },
        { "ANTI_SELL", "Can't be sold to an NPC shop." },
        { "ANTI_EMPIRE_A", "Characters of Shinsoo (red empire) can't use it." },
        { "ANTI_EMPIRE_B", "Characters of Chunjo (yellow empire) can't use it." },
        { "ANTI_EMPIRE_C", "Characters of Jinno (blue empire) can't use it." },
        { "ANTI_SAVE", "Not saved: it is gone after logout." },
        { "ANTI_GIVE", "Can't be traded or given to another player." },
        { "ANTI_PKDROP", "Never dropped when the owner dies in PvP." },
        { "ANTI_STACK", "A stack of it can't be split." },
        { "ANTI_MYSHOP", "Can't be put in a private shop." },
        { "ANTI_SAFEBOX", "Can't be put in the storeroom." },
        { "ANTI_QUICKSLOT", "Can't be put on the quickslot bar." },
        { "ANTI_CHANGELOOK", "Can't be used in a look change (transmutation)." },
        { "ANTI_REINFORCE", "Bonuses can't be added to it." },
        { "ANTI_ENCHANT", "Its bonuses can't be changed." },
        { "ANTI_ENERGY", "Can't be turned into energy fragments." },
        { "ANTI_PETFEED", "Can't be fed to a pet." },
        { "ANTI_ACCE", "Can't be absorbed into a sash." },
        { "ANTI_MAIL", "Can't be sent by mail." },

        { "ITEM_TUNABLE", "Can be upgraded at the blacksmith." },
        { "ITEM_SAVE", "Saved in the database." },
        { "ITEM_STACKABLE", "Several pieces stack in one slot." },
        { "COUNT_PER_1GOLD", "Shop price is a count: that many pieces sell for 1 gold." },
        { "ITEM_SLOW_QUERY", "Saved to the database less often." },
        { "ITEM_UNIQUE", "A character can hold only one." },
        { "CONFIRM_WHEN_USE", "Asks for confirmation before it is used." },
        { "QUEST_USE", "Using it runs its quest (the quest decides what happens)." },
        { "QUEST_USE_MULTIPLE", "Using it runs its quest, and it can be used again." },
        { "QUEST_GIVE", "Giving it to an NPC runs a quest." },
        { "LOG", "Its trades and uses are written to the server log." },
        { "ITEM_APPLICABLE", "Can be dragged onto another item to apply it." },

        { "WEAR_BODY", "Worn as armour." },
        { "WEAR_HEAD", "Worn as a helmet." },
        { "WEAR_FOOTS", "Worn as shoes." },
        { "WEAR_WRIST", "Worn as a bracelet." },
        { "WEAR_WEAPON", "Held as a weapon." },
        { "WEAR_NECK", "Worn as a necklace." },
        { "WEAR_EAR", "Worn as earrings." },
        { "WEAR_SHIELD", "Held as a shield." },
        { "WEAR_UNIQUE", "Worn in a special (unique) slot." },
        { "WEAR_ARROW", "Goes in the arrow slot." },
        { "WEAR_HAIR", "Worn as a hairstyle." },
        { "WEAR_ABILITY", "Goes in an ability slot." },
        { "WEAR_PENDANT", "Worn as a talisman." },
        { "WEAR_GLOVE", "Worn as a glove." },

        { "PARA", "Immune to paralysis." },
        { "CURSE", "Immune to curses." },
        { "STUN", "Immune to stun." },
        { "SLEEP", "Immune to sleep." },
        { "SLOW", "Immune to slow." },
        { "POISON", "Immune to poison." },
        { "TERROR", "Immune to terror (fear)." },
        { "REFLECT", "Immune to damage reflection." },
        { "FALL", "Can't be knocked down." },

        { "ANIMAL", "Counts as an animal (\"strong against animals\" bonuses)." },
        { "UNDEAD", "Counts as undead (\"strong against undead\" bonuses)." },
        { "DEVIL", "Counts as a devil (\"strong against devils\" bonuses)." },
        { "HUMAN", "Counts as human (\"strong against half-humans\" bonuses)." },
        { "ORC", "Counts as an orc (\"strong against orcs\" bonuses)." },
        { "MILGYO", "Counts as mystic (\"strong against mystics\" bonuses)." },
        { "INSECT", "Counts as an insect (\"strong against insects\" bonuses)." },
        { "DESERT", "Counts as a desert monster (\"strong against desert monsters\" bonuses)." },
        { "TREE", "Counts as a tree." },
        { "FIRE", "Fire monster." },
        { "ICE", "Ice monster." },
        { "ATT_ELEC", "Attacks with lightning." },
        { "ATT_FIRE", "Attacks with fire." },
        { "ATT_ICE", "Attacks with ice." },
        { "ATT_WIND", "Attacks with wind." },
        { "ATT_EARTH", "Attacks with earth." },
        { "ATT_DARK", "Attacks with darkness." },
        { "ZODIAC", "Zodiac monster." },
    };
    return map;
}

// Mob AI flags (AI_FLAG): REFLECT and FALL mean the mob does it, not that it resists it.
const HelpMap& Ai()
{
    static const HelpMap map = {
        { "AGGR", "Attacks players on sight." },
        { "NOMOVE", "Never moves from its spot." },
        { "COWARD", "Runs away when hurt." },
        { "NOATTSHINSU", "Doesn't attack players of Shinsoo (red empire)." },
        { "NOATTCHUNJO", "Doesn't attack players of Chunjo (yellow empire)." },
        { "NOATTJINNO", "Doesn't attack players of Jinno (blue empire)." },
        { "ATTMOB", "Attacks other monsters." },
        { "BERSERK", "Can go berserk: more damage and attack speed." },
        { "STONESKIN", "Can harden its skin: more defence." },
        { "GODSPEED", "Can speed up its attacks and movement." },
        { "DEATHBLOW", "Can land a deadly critical hit." },
        { "REVIVE", "Comes back to life once after dying." },
        { "HEALER", "Heals the monsters around it." },
        { "COUNT", "Every hit takes 1 HP, whatever the damage." },
        { "NORECOVERY", "Doesn't regain HP." },
        { "REFLECT", "Reflects part of the damage it takes." },
        { "FALL", "Can knock players down." },
        { "RATTSPEED", "Raises its attack speed." },
        { "RCASTSPEED", "Raises its casting speed." },
        { "RHP_REGEN", "Regains HP faster." },
        { "ELEMENT_BUFF_NONE", "No elemental buff." },
        { "ELEMENT_BUFF_FIRE", "Gains a fire buff." },
        { "ELEMENT_BUFF_ICE", "Gains an ice buff." },
        { "ELEMENT_BUFF_ELECT", "Gains a lightning buff." },
        { "ELEMENT_BUFF_WIND", "Gains a wind buff." },
        { "ELEMENT_BUFF_EARTH", "Gains an earth buff." },
    };
    return map;
}

std::string_view Find(const HelpMap& map, std::string_view token)
{
    const auto it = map.find(token);
    return it == map.end() ? std::string_view{} : it->second;
}

}

std::string_view TokenHelp(const Column& column, std::string_view token)
{
    if (column.field.starts_with("ai_flag"))
        return Find(Ai(), token);
    return Find(Common(), token);
}

}

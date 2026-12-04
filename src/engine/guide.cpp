#include "guide.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>

namespace ebt {

// One record per line. All wording is original to this project.
//   C|title|blurb
//   M|id|unlock|done|text|hint|at    main mission
//   S|id|unlock|done|text|hint|at    side mission
// at (optional): where to go, as world-pixel x,y points separated by ';'. They come
// from the ROM's character placement data (the person or spot the goal involves);
// indoor points are shown at the building entrance while you are outside.
// unlock/done: ';'-separated, any of: start, after:<id>, text:<phrase>,
// item:<name>, party:<id>. Text phrases are short pieces of the game's own
// dialogue, matched as the game prints them, so a mission appears exactly when
// the game hands the player that goal. An empty done list means the mission
// is ticked by hand, or completes once a later main mission unlocks.
// Mission text says only what the player has just been told; anything more
// goes in the hint, which stays hidden until the player asks for it.
static const char* kGuideData = R"GUIDE(
C|Onett|Your home town, the night something fell from the sky.
M|on_meteor|start||Something crashed on the hill north of your house. Find out what it was.|Walk north from your house and up the hill. If the police turn you back, go home to bed: someone will come knocking before morning.|2076,140
T|on_m_bat|start|item:Cracked bat|Find something to defend yourself with.|A present in your sister's room upstairs.|2648,336
T|on_m_pokey|after:on_m_bat|text:Pokey joins you|Answer the late-night knock at your door.|Go to bed after the police send you home. Your sister and the dog can help too.|2648,336
T|on_m_picky||text:Picky joins you|Find your neighbour's little brother on the hilltop.|He is at the left edge of the top of the hill.|2030,150
T|on_m_look||text:Buzz Buzz now joins you|Take a closer look at the meteorite.|Stay close to the crater on the way back down.|2076,140
M|on_home|after:on_meteor||Get Picky home safely.|Walk back down the hill to the house next to yours. In fights, the bee does most of the work.|2392,344
T|on_h_walk||beat:Starman Junior|Walk Picky back down the hill.|Something will try to stop you near your house. Just keep bashing.
T|on_h_stone||item:Sound Stone|Hear what your new companion has to tell you.|Stay at your neighbours' house.|2392,344
M|on_sanct1|text:There are eight points that you must visit||You learned about eight special places. Find the first one, Giant Step.|The path to Giant Step starts behind a locked shack in the north of town. The mayor has the key.|1460,556
T|on_g_gang||beat:Frank|A gang called the Sharks is making trouble all over town. Deal with their leader.|They hang out at the arcade. Level up a little first: a PSI move helps a lot.|1736,1128
T|on_g_robot||beat:Frankystein Mark II|Their leader has one more trick. Beat it.|He fights again straight after.
T|on_g_key||item:Key to the shack|Get the key to the locked shack.|The mayor at the town hall has it.|2016,1704
T|on_g_ant||beat:Titanic Ant|Find your way through the cave behind the shack.|Climb the ropes, go outside and in again. Something big waits at the shining spot.|1460,556
T|on_g_step||text:recorded the melody of the Giant Step|Record the melody of Giant Step.|The shining spot is just past where the big ant was.|1440,600;1096,304
M|on_road|after:on_sanct1||Find a way out of Onett.|The road south to the next town is closed by the police. Pay their chief a visit.|1600,1128
T|on_r_test||beat:Cop|The police station has a "test" for you.|The station is right of the bakery. The officers fight one after another, with no healing in between.|1600,1128
T|on_r_chief||beat:Captain Strong|Beat the chief of police.|He is the last of the test. Afterwards the roadblock opens.
S|on_map|after:on_home|item:Town map|Every town has a map you can carry. See if anyone in Onett will give you one.|The library, in the centre of town.|1656,1328
S|on_cap|after:on_home|item:Mr. Baseball cap|There is a hat to be found somewhere in Onett.|A boy in a tree house near the library.
S|on_betterbat|after:on_home|item:Tee ball bat;item:Sand lot bat;item:Minor league bat|Get a better weapon than the cracked bat.|The drugstore in Onett sells bats.
S|on_bracelet|after:on_home|item:Cheap bracelet;item:Copper bracelet|Buy something to protect yourself.|The Onett drugstore sells a cheap bracelet.
S|on_charm|open:on_g_key|item:Travel charm|The two men by the locked shack have something for you.|Talk to them after opening the shack.|1460,556
S|on_escargo|after:on_home|text:this is Escargo Express|Find out how to have your extra things kept for you.|Phone the delivery service: they hold what you cannot carry and bring it back when you call.
S|on_comp1|open:on_meteor|defeated:5|Start your enemy compendium: defeat 5 different kinds of enemies.|Every new kind you beat is added in Stats > Enemies.
S|on_lv5|open:on_meteor|level:5|Grow stronger: reach level 5.|The enemies around Onett are good practice.
S|on_items1|after:on_home|found:10|Fill your bag: hold 10 different items.|Shops, presents and things enemies drop all count. See Stats > Items.
S|on_gifts|after:on_home|flags:320,322,325,326,3ca|Open every present around here.|Onett (your own room too) and the cave at Giant Step. Trash cans do not count.
S|on_photos|photos:1|flags:2ba,2bb|The photographer turns up at special spots as you travel. Get every picture he takes around here.|Album photos 1-2. One needs you to own a house on the hill first. He appears as you pass his spot, and some spots only work for a while, so a missed picture can be gone for good. Adventure > Album shows which numbers you still need.
C|Twoson|The next town over, where a girl has gone missing.
M|tw_paula|after:on_road;text:I know you have telepathy||People in Twoson are worried about a missing girl. Find out what happened to her.|She was taken from the preschool. Follow the trail east.|1408,6560
T|tw_p_ever||beat:Everdred|The boss of Burglin Park knows something. Pay him a visit.|In the park in the middle of town.|1368,6872
T|tw_p_phone||item:Receiver phone|Meet the young inventor Apple Kid.|Bring him some food and help fund his invention. His mouse brings you a phone.|1888,7376
T|tw_p_eraser||item:Pencil eraser;text:Are you calling about the delivery of the|A statue shaped like a pencil blocks the valley road east. Get something that can clear it.|Look at the statue first; then the inventor calls. Find him in Burglin Park.|4648,1400
T|tw_p_village||item:Franklin badge;beat:Mr. Carpainter|Find the missing girl in the village past the valley.|Through the valley, take the cave at the bottom right. She is locked in a cabin up the left cave.|4808,1856
T|tw_p_boss||beat:Mr. Carpainter|Defeat the man in charge of the village.|He waits at the top of the big blue building. Carry the badge she gave you: it turns his lightning back on him.|4808,1856
T|tw_p_free||party:2|Free the missing girl.|He leaves a key behind; take it to the cabin.|4808,1856
M|tw_sanct2|party:2||Find the second sanctuary, the Lilliput Steps.|A cave near the village drugstore leads there.|3976,1104
T|tw_s_mole||beat:Mondo Mole|Get through the cave near the village.|A huge mole guards the end. It can be paralysed.
T|tw_s_mel||text:recorded the melody of the Lilliput Steps|Record the melody of the Lilliput Steps.
M|tw_band|text:is up to their eyes in debt||The band at the Chaos Theater is buried in debt. Help them, and they can help you.|Someone in Twoson owes you a reward. Spend it at the theatre.|2176,6568
T|tw_b_pass||item:Backstage pass|Get into the Chaos Theater.|Two band members wait by the black van outside.
T|tw_b_money||item:Wad of bills|Find the money to clear the band's debt.|Someone who wanted to see you in Burglin Park has a reward waiting.
T|tw_b_bus||text:We can take you to Threed in our tour bus|Pay off the band's debt at the Chaos Theater.|The manager's room is on the far left.
S|tw_parents|party:2||Let her parents know she is safe.|Their house is next to the preschool in Twoson. There is a present upstairs.|1408,6560
S|tw_bike|after:on_road|item:Bicycle|Get a bicycle to get around faster.|The bike shop in Twoson. Ride it with Y when you are on your own.
S|tw_teddy|after:on_road|item:Teddy bear|Get a teddy bear: it takes hits for the party.|One waits upstairs in a house in Twoson; the department store sells them too.
S|tw_mouse|after:on_road|item:Exit mouse|Get a gadget that leads you out of caves.|A mouse family in the first house in Twoson shares one.
S|tw_hardhat|open:tw_p_village|item:Hard hat|Find a sturdier hat in the valley.|A present in the far upper-left of the valley.
S|tw_pan|party:2|item:Fry pan;item:Thick fry pan;item:Deluxe fry pan;item:Chef's fry pan|Get your new friend a frying pan to fight with.|The village drugstore sells one.
S|tw_ribbon|party:2|item:Ribbon;item:Red ribbon|Find a ribbon for your new friend.|The village drugstore sells one.
S|tw_comp|open:tw_paula|defeated:15|Grow your compendium: defeat 15 different kinds of enemies.|See Stats > Enemies.
S|tw_lv10|open:tw_paula|level:10|Grow stronger: reach level 10.
S|tw_items|open:tw_band|found:25|Fill your bag: hold 25 different items.
S|tw_gifts|open:tw_paula|flags:329,32a,32e,32f,330,331,332,333,334,335,336,35c,35d|Open every present around here.|Twoson, Peaceful Rest Valley, Happy Happy Village and the Lilliput Steps. Trash cans do not count.
S|tw_photos|open:tw_paula|flags:2bc,2bd,2be,2bf|The photographer turns up at special spots as you travel. Get every picture he takes around here.|Album photos 3-6. He appears as you pass his spot, and some spots only work for a while, so a missed picture can be gone for good. Adventure > Album shows which numbers you still need.
C|Threed and Winters|A gloomy town past a haunted tunnel, and a cold school far to the north.
M|th_town|after:tw_band||Look around Threed. Something is very wrong with this town.|Things will not go to plan at the hotel. When the story moves somewhere else, follow it there.|5536,9008
M|wi_jeff|text:Hi, it's me--Tony||A boy far to the north has heard the call. Help him on his way.|Raid the school lockers, then head south across the lake.|496,2312
T|wi_j_key||item:Bad key machine|Get past the school's locked gate.|Your roommate's friend downstairs has a key. It does not quite work, so ask again.
T|wi_j_lake||text:The Bubble Monkey joins you|Find a way across the lake south of the school.|A monkey who loves bubble gum can help. Wait on the dirt circle by the shore.
T|wi_j_maze||text:I'm Brick Road|Make your way through the maze cave beyond the lake.|Its builder is somewhere inside.
T|wi_j_lab||text:I call the Sky Runner|Reach the laboratory past the stone circle.|Sneak past the cave boys. The scientist there has an old invention for you.
M|th_zombies|after:wi_jeff||Threed is overrun by zombies. Find a way to drive them out.|Your Twoson inventor sends a trap by delivery. Put it inside the big tent and sleep at the hotel.|5536,9008
T|th_z_tent||beat:Boogey Tent|Something lurks in the tent at the south of town.|Go in ready for a fight. Check the trash can it leaves behind.
T|th_z_paper||item:Zombie paper|Get the trap your inventor friend is sending.|Wait for the phone call, then collect the delivery.
T|th_z_barf||beat:Mini Barf|Set the trap in the circus tent, then clear the way under the graveyard.|Lay it out in the tent, sleep at the hotel, then go down the ladder the zombies were blocking.
M|th_saturn|text:Belch really loves Fly Honey;text:The zombies' leader likes Fly Honey||Find the way through the waterfall to the factory beyond.|Stand in front of Grapefruit Falls and do nothing at all for three minutes.|272,7776
T|th_s_honey||item:Jar of Fly Honey|Make sure you have some Fly Honey.|It was in the trash can left after the fight in the tent. Keep it.
T|th_s_wait||text:Mr. Saturn must have told you to wait for three minutes|Find out how to pass Grapefruit Falls.|The people of Saturn Valley know. Then stand still at the falls.
T|th_s_belch||beat:Master Belch|Defeat the boss of the factory.|Use the Fly Honey in battle.
M|th_sanct3|after:th_saturn|text:recorded the melody of the Milky Well|Find the third sanctuary, the Milky Well.|The cave at the upper right of Saturn Valley.|272,7776
T|th_m_sprout||beat:Trillionage Sprout|Get to the end of the cave.|A giant sprout guards it.
T|th_m_mel||text:recorded the melody of the Milky Well|Record the melody of the Milky Well.
S|th_fix|party:3||Your new friend can repair broken gadgets.|Carry broken items in his bag and sleep at a hotel; with enough IQ he fixes one each night.
S|th_jeffgun|party:3|item:Toy air gun;item:Stun gun;item:Magnum air gun|Get your inventor friend a better gun.|A dealer hides behind a building in Threed; the cave beyond the lake has one too.
S|th_ness3|open:th_zombies|item:Minor league bat;item:Mr. Baseball bat|Upgrade your bat again.|The Threed drugstore.
S|th_silver|open:th_saturn|item:Silver bracelet|Find a silver bracelet.|Under the graveyard in Threed, or the Saturn Valley shop.
S|th_comp|open:th_zombies|defeated:30|Grow your compendium: defeat 30 different kinds of enemies.
S|th_lv18|open:th_zombies|level:18|Grow stronger: reach level 18.
S|th_items|open:th_saturn|found:40|Fill your bag: hold 40 different items.
S|th_mel|after:th_sanct3|melodies:3|Collect three of the eight melodies.|Check the Sound Stone in your Goods to hear them.
S|th_gifts|open:th_town|flags:33b,33c,32d,33d,33e,33f,340,341,342,343,344,345,346,347,348,349,34a,34b,34c,35e,35f|Open every present around here.|Threed (two caskets under the graveyard), the school dorm in Winters, the maze cave past the lake, Saturn Valley and the Milky Well. Trash cans do not count.
S|th_photos|open:th_town|flags:2c0,2c1,2c2,2c3,2c4,2c5|The photographer turns up at special spots as you travel. Get every picture he takes around here.|Album photos 7-12. He appears as you pass his spot, and some spots only work for a while, so a missed picture can be gone for good. Adventure > Album shows which numbers you still need.
S|th_truffle|item:Insignificant item|item:Magic truffle|You found something that seems worthless. Maybe someone would want it anyway.|A patient upstairs in the Twoson hospital.
C|The desert and Fourside|A long, hot road to the big city.
M|de_road|after:th_sanct3||Head for the big city of Fourside.|Take the bus from Threed. When it gets stuck in traffic, walk on through the desert.|3040,4040
S|de_lens|text:I lost a pair of contact lenses here in the Dusty Dunes Desert|item:Contact lens|Someone lost a contact lens in the desert sand.|It glints near a buried Double Burger in the west. The owner waits at the Fourside bakery, second floor.|2960,9040
S|de_worm|after:th_sanct3|beat:Criminal Caterpillar|A rare caterpillar roams the desert. Catch it for a lot of experience.|Sneak up on it from behind.
S|de_bat|after:th_sanct3|item:Mr. Baseball bat;item:Big league bat|Buy the bat sold at the desert drugstore.|The drugstore where the bus got stuck.
M|fs_diamond|text:there is someone who's starving||The band is in trouble again, and a miner in the desert needs help.|The man digging near the desert drugstore. Feed him, then visit his mine.|1280,10008
T|fs_d_moles||beat:Guardian Digger|Clear the mine of the giant moles.|There are five; they bounce back physical attacks, so use PSI and items.
T|fs_d_gem||item:Diamond|Collect the miners' reward.|Talk to the miner outside, then cross the bridge to Fourside.
M|fs_store|after:fs_diamond||Something strange is going on in Fourside.|Free the band at the theatre, then go shopping at the department store.|3040,4040
T|fs_s_spook||beat:Dept. Store Spook|Find out what happened at the department store.|Go shopping; stay to the end. Then up to the fourth-floor office.
T|fs_s_moon||met:Abstract Art|Find the way into the strange town behind the cafe.|Help the crowd in the alley, then check behind the cafe counter.
T|fs_s_mani||beat:Evil Mani-Mani|Find the source of the strangeness.|Not everything there means what it says: yes is no.
M|fs_tower|text:To meet Geldegarde Monotoli, you'll need our help||Reach the top of the Monotoli building.|A cave of monkeys in the desert ends with a teacher. With the band's help, the lifts take you to the 48th floor.|3040,4040
T|fs_t_yogurt||item:Yogurt dispenser|Find the teacher at the end of the monkey caves.|The ladder north of the desert drugstore. Bring food, the Pencil eraser and patience: the monkeys trade.
T|fs_t_robot||beat:Clumsy Robot|Get to the 48th floor of the Monotoli building.|Bring the maid what she wants, then follow her. Its PSI shield bounces magic: just bash.
M|fs_sanct4|after:fs_tower|text:recorded the melody of the Rainy Circle|Find the fourth sanctuary, the Rainy Circle.|It is back in Winters, in the cave north of the stone circle.|496,2312
T|fs_r_shroom||beat:Shrooom!|Get to the end of the cave north of the stone circle.|Something fungal waits there.
T|fs_r_mel||text:recorded the melody of the Rainy Circle|Record the melody of the Rainy Circle.
S|fs_teleport|text:I'll teach you teleportation|text:learned how to use PSI Teleportation|Someone offered to teach you teleportation.|Make the trade the monkey asks for, then learn it. Teleport needs a long straight run-up.
S|fs_bear|after:fs_diamond|item:Super plush bear|Get a super plush bear: it takes hits for the party.|The top floor of the Fourside department store.
S|fs_pendant|open:fs_s_moon|item:Night pendant|Find a pendant hidden in the strange town.|A present somewhere in that town.
S|fs_pan|after:th_sanct3|item:Deluxe fry pan;item:Chef's fry pan|Get a better frying pan.|The desert drugstore sells one.
S|fs_comp|open:fs_diamond|defeated:45|Grow your compendium: defeat 45 different kinds of enemies.
S|fs_lv25|open:fs_diamond|level:25|Grow stronger: reach level 25.
S|fs_items|open:fs_store|found:55|Fill your bag: hold 55 different items.
S|fs_mel|after:fs_sanct4|melodies:4|Collect half of the eight melodies.
S|fs_gifts|open:de_road|flags:372,373,374,375,376,377,378,379,37a,37c,37d,37f,380,381,382,383,384,385,386,387,37b,37e,38b,38c,38d,38e,38f,389,38a,363,365,367,368,369,36a,36b,36c,36d,36e,36f,370,371,35b|Open every present around here.|The desert, the gold mine, the Monotoli building, the strange town behind the cafe, the monkey caves and the Rainy Circle. Trash cans do not count.
S|fs_photos|open:de_road|flags:2c6,2c7,2c8,2c9,2ca,2cb,2cc|The photographer turns up at special spots as you travel. Get every picture he takes around here.|Album photos 13-19. One needs a lost seed returned, another the mine cleared. He appears as you pass his spot, and some spots only work for a while, so a missed picture can be gone for good. Adventure > Album shows which numbers you still need.
C|Summers and Dalaam|A seaside resort, and a kingdom in the clouds.
M|su_stoic|text:You need to make a reservation by phone to go to the Stoic Club||Get into the Stoic Club. You need a reservation by phone.|A man in a house near the harbour knows the number. Inside the club, someone has a cake you should eat.|4432,2824
M|da_poo|after:su_stoic|party:4|Follow the prince of Dalaam through his training.|Accept every trial, however strange it sounds. He joins you in Summers afterwards.|4560,3592
M|su_museum|party:4|item:Hieroglyph copy|Visit the museum in Summers.|The guard loves jewellery: the prince is carrying a small gem. Ask for a copy of what you read on the wall.|6000,2712
M|fs_venus|text:It's me, Mr. Spoon from the Fourside Museum||The man from the Fourside museum wants something from you.|He is a fan of the singer at the Topolla Theater. Watch her show, then go backstage.|3040,4040
T|fs_v_ticket||item:Show ticket|Get a ticket for the singer's show.|Buy one at the Topolla Theater.
T|fs_v_banana||item:Signed banana|Get the singer's autograph.|Watch the show, then visit her through the left door.
M|su_sanct5|item:Signed banana||Find the fifth sanctuary, Magnet Hill.|Show the autograph to the man at the far left of the Fourside museum. The sewers lead to Magnet Hill.|3040,4040
T|su_m_rat||beat:Plague Rat of Doom|Get through the sewers under Fourside.|Something nasty lives down there. Bring teddy bears and cures for poison.
T|su_m_mel||text:recorded the melody of Magnet Hill|Record the melody of Magnet Hill.
T|su_m_key||item:Carrot key|Open the chest by the sanctuary.|What is inside opens the way to the next one.
M|su_sanct6|text:you should go to Dalaam and give it to the bunny at Pink Cloud;item:Carrot key||Take what you found to the bunny at Pink Cloud, in Dalaam.|Teleport to Dalaam and use the key on the rabbit statues at the bottom left.|4560,3592
T|su_p_storm||beat:Thunder and Storm|Get to the end of Pink Cloud.|Stormy weather guards it: a badge that turns lightning helps.
T|su_p_mel||text:recorded the melody of the Pink Cloud|Record the melody of Pink Cloud.
S|da_bracer|after:da_poo|item:Bracer of kings|Find the royal bracer hidden in Pink Cloud.|At the bottom of the long rope ladder on the far left.
S|su_comp|open:su_stoic|defeated:60|Grow your compendium: defeat 60 different kinds of enemies.
S|su_lv35|open:da_poo|level:35|Grow stronger: reach level 35.
S|su_items|open:su_museum|found:70|Fill your bag: hold 70 different items.
S|su_mel|after:su_sanct6|melodies:6|Collect six of the eight melodies.
S|su_gifts|open:su_stoic|flags:39b,39c,39d,39e,39f,3a0,3a1,3a2,3a3,3a4,3a5,3a6,388,3a7,3a8,3a9,3aa,3ac,3ae,3af,3b0|Open every present around here.|Inside the Dungeon Man, the chest by Magnet Hill, the palace of Dalaam and Pink Cloud. Trash cans do not count.
S|su_photos|open:su_stoic|flags:2cd,2ce,2d0,2d1,2d2,2d3|The photographer turns up at special spots as you travel. Get every picture he takes around here.|Album photos 20, 21 and 23-26. Some need the prince with you. He appears as you pass his spot, and some spots only work for a while, so a missed picture can be gone for good. Adventure > Album shows which numbers you still need.
C|Scaraba and Deep Darkness|Across the sea to the desert kingdom, and into the swamp.
M|sc_sail|after:su_sanct6|beat:Kraken|Find a way across the sea to Scaraba.|Ships leave from the Summers harbour; the fare is per person. Something big waits at sea.|4432,2824
M|sc_pyramid|text:You need to be able to read hieroglyphs to solve the mystery of the Pyramid||Solve the mystery of the Pyramid.|The copy from the museum shows the way: step on the stones in front of the sphinx in its order.|1784,4888
T|sc_p_general||beat:Guardian General|Get through the Pyramid to its guard.|Head right through each room. Its defence is high but its HP is low.
T|sc_p_eye||item:Hawk eye|Find what the old coffin was hiding.|Step on the odd tile in the last room, then go back to the altar.
M|sc_sub|item:Key to the tower;text:There's an old submarine at the back of the dungeon||Find a way across to the swamp beyond Scaraba.|The key opens the walking tower to the north-west. Take the third rope on the first floor; at the top, the second hole.|1216,4208
T|sc_s_top||text:There's an old submarine at the back of the dungeon|Find the tower's maker inside.|Read the signs; take the third of the four rope ladders.
M|dd_swamp|after:sc_sub||Cross the swamp of Deep Darkness.|Use what you found in the Pyramid to light up the dark. Deep water slowly drains HP.|5632,7168
T|dd_s_barf||beat:Master Barf|Get through to the far side of the swamp.|Something foul blocks the way. A multi bottle rocket from the dealer shreds it.
S|sc_egg|after:sc_sail|item:Chick;item:Chicken|Keep the egg from the desert warm until it hatches.|Carry it with you for a while.
S|sc_band|open:sc_pyramid|item:Diamond band|Find the treasure in the Pyramid's caskets.|Check every casket along the way.
S|sc_worm|after:sc_sail|beat:Master Criminal Worm|A rare worm roams Scaraba. Catch it for a lot of experience.|Sneak up on it from behind.
S|dd_love|after:sc_sub|item:Monkey's love|A monkey in the swamp wants to learn something you know.|Teach him to teleport.
S|dd_casey|open:dd_swamp|item:Casey bat|Win the bat the swamp's boss carries.|It drops it when beaten. Powerful, but it often misses.
S|sc_sword|after:sc_sail|item:Sword of kings|Rumour says the star warriors carry a royal sword. Find one.|The golden star warriors under the stone circle drop it, rarely, before their leader falls.
S|sc_comp|open:sc_pyramid|defeated:80|Grow your compendium: defeat 80 different kinds of enemies.
S|sc_lv45|open:sc_pyramid|level:45|Grow stronger: reach level 45.
S|sc_items|open:dd_swamp|found:90|Fill your bag: hold 90 different items.
S|sc_gifts|open:sc_sail|flags:395,396,397,398,399,39a,3b1,3b2,3b3,3b4,3b5,3b6|Open every present around here.|The stone guards inside the Pyramid, and Deep Darkness.
S|sc_photos|open:sc_sail|flags:2d4,2d5,2d6,2d7|The photographer turns up at special spots as you travel. Get every picture he takes around here.|Album photos 27-30. He appears as you pass his spot, and some spots only work for a while, so a missed picture can be gone for good. Adventure > Album shows which numbers you still need.
C|Tenda Village and the Underworld|A shy people, and a land of giants beneath them.
M|te_book|text:To correct shyness, you should let that person read a self-help book;text:Please use the book to help the shy Tenda tribe|item:Shyness book|The Tenda are too shy to help. They need a self-help book.|Your inventor friend had it. Things to do in Winters come first: a new eraser machine, and the base under the stone circle.|4512,7112
T|te_b_eraser||item:Eraser eraser|Get the new machine from the laboratory in Winters.|A mouse by the table has it.
T|te_b_base||beat:Starman Deluxe|Investigate the base under the stone circle in Winters.|Use the new machine on the statue inside. Get rid of the leader's shield and ignore the helpers it calls.
T|te_b_book||item:Shyness book|Find the self-help book.|It was returned to the Onett library: the far-left bookcase.
M|te_sanct7|item:Shyness book||Find the seventh sanctuary, Lumine Hall.|Give the book to the Tenda chief. A strong villager opens the way down.|4512,7112
T|te_l_kraut||item:Tendakraut|Help the Tenda chief get over his shyness.|Use the book while facing him.
T|te_l_spec||beat:Electro Specter|Get to the end of the caves below the village.|Something charged guards it. The lightning badge and counter-PSI gadgets help.
T|te_l_mel||text:recorded the melody of Lumine Hall|Record the melody of Lumine Hall.
M|te_sanct8|after:te_sanct7||Find the last sanctuary, the Fire Spring.|Cross the land of giants to the south-west.|2600,2808
T|te_f_dog||beat:Carbon Dog;beat:Diamond Dog|Get to the end of the volcano caves.|A fiery dog stands guard, and it has a second form.
T|te_f_mel||text:recorded the melody of the Fire Spring|Record the melody of the Fire Spring.
S|te_diadem|open:te_l_spec|item:Diadem of kings|Find the royal crown hidden in Lumine Hall.|Check every present in the caves.
S|te_rabbit|open:te_l_spec|item:Rabbit's foot|Find the lucky charm near Lumine Hall's sanctuary.|Left of the shining spot.
S|te_sea|after:te_sanct7|item:Sea pendant|Find a pendant that protects from fire and ice.|A present in the land of giants. Equip it before the last sanctuary.
S|te_cloak|after:te_sanct7|item:Cloak of kings|Find the royal cloak in the land of giants.|North of the second hot spring.
S|te_cherub|open:te_f_dog|item:Cherub's band|Find the band hidden in the volcano caves.|On the far right.
S|te_moonbeam|open:te_f_dog|item:Moon beam gun|Find a better gun in the volcano caves.|Check every present.
S|te_comp|open:te_book|defeated:100|Grow your compendium: defeat 100 different kinds of enemies.
S|te_lv55|open:te_sanct7|level:55|Grow stronger: reach level 55.
S|te_items|open:te_sanct8|found:110|Fill your bag: hold 110 different items.
S|te_mel|after:te_sanct8|melodies:8|Collect all eight melodies.
S|te_gifts|open:te_book|flags:3b7,3b8,3b9,3ba,3bb,3bc,3bd,3be,3bf,3c1,3c2,3c3,3c4,3c5,3c6,3c7,3c8,3c9,328,34d,34e,34f,350,351,352,353,354,32c|Open every present around here.|The base under the stone circle, Lumine Hall, the Lost Underworld and the Fire Spring.
S|te_photos|open:te_book|flags:2cf,2d8|The photographer turns up at special spots as you travel. Get every picture he takes around here.|Album photos 22 and 31. He appears as you pass his spot, and some spots only work for a while, so a missed picture can be gone for good. Adventure > Album shows which numbers you still need.
S|te_saturn|after:te_b_base|item:Saturn ribbon|A friend you rescued under the stone circle has a gift for whoever saved him.|Talk to the Mr. Saturn where the captives were, after their leader falls and before you leave. It is easy to miss.
S|te_gaia|open:te_l_spec|item:Gaia beam|Your inventor friend's strongest gun starts as a broken part.|A floating sphere in Lumine Hall very rarely drops a broken antenna. Jeff can fix it once his IQ is high enough.
S|te_star|open:te_f_dog|item:Star pendant|Find the best pendant of all: it guards against everything.|The psychic soldiers in the Fire Spring drop it, very rarely.
S|te_holypan|after:te_sanct7|item:Holy fry pan|Get your friend the best frying pan.|Somewhere in the land of giants sells it.
S|te_kings|open:te_sanct7|items:Sword of kings,Bracer of kings,Diadem of kings,Cloak of kings|Gather all four royal treasures for the prince.|Pink Cloud, Lumine Hall, the land of giants, and a rare drop under the stone circle (gone once that base falls).
C|The final journey|Everything leads to one place.
M|fi_magicant|text:This is the realm of Magicant||Explore the realm of your own mind.|Its far end is the Sea of Eden.|6016,4512
S|fi_mbat|open:fi_magicant|item:Magicant bat|Find the bat hidden in the realm of your mind.|At the top of the path. Do not miss it.
S|fi_goddess|open:fi_magicant|item:Goddess band|Find the band hidden in the realm of your mind.
M|fi_phase|text:A very special substance is necessary to complete the Phase Distorter|item:Meteorite piece|The scientists need a very special substance for their machine.|Think back to the very first night.|272,7776
M|fi_end|after:fi_phase||Travel to the past and finish it.|Stock up first: there is no coming back.|272,7776
T|fi_e_bat||item:Legendary bat|Find the legendary weapon in the Cave of the Past.|Head west from the start.
T|fi_e_cave||beat:Ultimate Octobot;beat:Final Starman|Fight your way through the Cave of the Past.|Keep everyone healed; the strongest enemies of the game live here.
T|fi_e_last||met:Giygas|Face what waits at the end.|If nothing seems to work, remember what your friend does best.
S|fi_gutsy|open:fi_end|item:Gutsy bat|A rare, powerful bat is carried by the mechanical sea monsters of the Cave of the Past.|They drop it, very rarely.
S|fi_comp|open:fi_magicant|defeated:130|Grow your compendium: defeat 130 different kinds of enemies.
S|fi_bestiary|open:fi_magicant|compendium:|Complete the enemy compendium.|Stats > Enemies shows who is left. An enemy that can vanish counts once you have met it; one that vanished before you met it is no longer listed.
S|fi_lv70|open:fi_magicant|level:70|Grow stronger: reach level 70.
S|fi_items|open:fi_magicant|found:130|Fill your bag: hold 130 different items.
S|fi_gifts|open:fi_magicant|flags:3cb,3cc,3cd,3ce,3cf,3ab,3ad,3d0|Open every present around here.|Magicant (once you leave it, you cannot go back) and the Cave of the Past.
S|fi_allgifts|open:fi_magicant|flags:320,322,325,326,3ca,329,32a,32e,32f,330,331,332,333,334,335,336,35c,35d,33b,33c,32d,33d,33e,33f,340,341,342,343,344,345,346,347,348,349,34a,34b,34c,35e,35f,372,373,374,375,376,377,378,379,37a,37c,37d,37f,380,381,382,383,384,385,386,387,37b,37e,38b,38c,38d,38e,38f,389,38a,363,365,367,368,369,36a,36b,36c,36d,36e,36f,370,371,35b,39b,39c,39d,39e,39f,3a0,3a1,3a2,3a3,3a4,3a5,3a6,388,3a7,3a8,3a9,3aa,3ac,3ae,3af,3b0,395,396,397,398,399,39a,3b1,3b2,3b3,3b4,3b5,3b6,3b7,3b8,3b9,3ba,3bb,3bc,3bd,3be,3bf,3c1,3c2,3c3,3c4,3c5,3c6,3c7,3c8,3c9,328,34d,34e,34f,350,351,352,353,354,32c,3cb,3cc,3cd,3ce,3cf,3ab,3ad,3d0|Open every present in the world.|Each chapter's gift hunt lists its places. Magicant's cannot be opened later.
S|fi_album|open:fi_magicant|photos:32|Fill the photo album: all 32 of the photographer's pictures.|Adventure > Album shows which numbers are missing. The last one comes by itself at the very end.
S|fi_earth|open:fi_magicant|item:Earth pendant|A shop in the realm of your mind sells a pendant found nowhere else.|Buy it before you leave: you cannot come back.
S|fi_ribbon|open:fi_end|item:Goddess ribbon|The ghosts of star warriors carry the best ribbon there is.|They haunt the Cave of the Past (and Onett, near the end). It drops very rarely.
S|fi_pendants|open:fi_magicant|items:Flame pendant,Rain pendant,Night pendant,Sea pendant,Earth pendant,Star pendant|Collect every kind of pendant.|The monkey caves, the Pyramid, the strange town, the land of giants, Magicant's shop and a rare drop in the Fire Spring. After Magicant, a Saturn Valley vendor sells three of them.
)GUIDE";

static std::string norm(const std::string& s) {
  std::string o;
  for (unsigned char ch : s) if (std::isalnum(ch)) o += (char)std::tolower(ch);
  return o;
}

static std::vector<Cond> parseConds(const std::string& s) {
  std::vector<Cond> out;
  std::stringstream ss(s);
  std::string part;
  while (std::getline(ss, part, ';')) {
    if (part.empty()) continue;
    size_t k = part.find(':');
    Cond c;
    c.kind = part.substr(0, k);
    c.arg = k == std::string::npos ? "" : part.substr(k + 1);
    if (c.kind == "text") c.arg = norm(c.arg);
    out.push_back(c);
  }
  return out;
}

// Each main and side mission's title: id|title. Original wording, and no more than the
// mission's own text already says.
static const char* kTitles = R"TITLES(
on_meteor|The Night Visitor
on_home|Walking Picky Home
on_sanct1|The First Sanctuary
on_road|Roadblock
on_map|A Map of Onett
on_cap|The Lost Cap
on_betterbat|Batter Up
on_bracelet|Arm Yourself
on_charm|A Gift by the Shack
on_escargo|Spare Pockets
on_comp1|First Entries
on_lv5|First Steps
on_items1|Pockets Full
tw_paula|The Missing Girl
tw_sanct2|The Second Sanctuary
tw_band|Debts of the Stage
tw_parents|Safe and Sound
tw_bike|Two Wheels
tw_teddy|A Loyal Bear
tw_mouse|The Way Out
tw_hardhat|Hard Hat Zone
tw_pan|Kitchen Armory
tw_ribbon|A Ribbon of Her Own
tw_comp|Taking Notes
tw_lv10|Finding Your Feet
tw_items|Collector
th_town|Something Wrong in Threed
wi_jeff|The Boy in the North
th_zombies|Night of the Living Town
th_saturn|Beyond the Falls
th_sanct3|The Third Sanctuary
th_fix|Tinkerer's Touch
th_jeffgun|A Sharper Shot
th_ness3|Swing Harder
th_silver|Silver Lining
th_comp|Bestiary Builder
th_lv18|Battle-Tested
th_items|Treasure Trove
th_mel|Three Notes
de_road|City Bound
de_lens|Needle in the Sand
de_worm|Desert Crawler
de_bat|Desert Slugger
fs_diamond|Encore Trouble
fs_store|Strange Days in Fourside
fs_tower|To the Top
fs_sanct4|The Fourth Sanctuary
fs_teleport|Lessons in Speed
fs_bear|A Bigger Bear
fs_pendant|The Hidden Pendant
fs_pan|A Better Pan
fs_comp|Know Your Foes
fs_lv25|Hardened
fs_items|Overflowing Bag
fs_mel|Halfway There
su_stoic|Members Only
da_poo|The Prince's Trial
su_museum|A Day at the Museum
fs_venus|A Collector's Request
su_sanct5|The Fifth Sanctuary
su_sanct6|The Sixth Sanctuary
da_bracer|The Royal Bracer
su_comp|Seasoned Hunter
su_lv35|Veteran
su_items|Hoarder's Pride
su_mel|Six of Eight
sc_sail|Across the Sea
sc_pyramid|Secrets of the Pyramid
sc_sub|Passage to the Swamp
dd_swamp|Into the Darkness
sc_egg|Keep It Warm
sc_band|Casket Treasure
sc_worm|Sand Crawler
dd_love|Monkey Business
dd_casey|The Boss's Bat
sc_sword|Blade of Legend
sc_comp|Monster Scholar
sc_lv45|Seasoned Hero
sc_items|Curio Cabinet
te_book|Courage in Print
te_sanct7|The Seventh Sanctuary
te_sanct8|The Last Sanctuary
te_diadem|The Royal Crown
te_rabbit|A Lucky Find
te_sea|Fire and Ice
te_cloak|The Giants' Cloak
te_cherub|Treasure in the Caves
te_moonbeam|A Brighter Shot
te_comp|Living Encyclopedia
te_lv55|Legend in the Making
te_items|Grand Collection
te_mel|The Full Song
fi_magicant|The Inner Realm
fi_mbat|A Bat of Dreams
fi_goddess|A Band of Dreams
fi_phase|A Rare Ingredient
fi_end|The Last Journey
fi_gutsy|Prize of the Deep
fi_comp|The Complete Record
fi_lv70|At the Peak
fi_items|Everything and More
on_gifts|Gift Hunt: Onett
on_photos|Photo Op: Onett
tw_gifts|Gift Hunt: Twoson
tw_photos|Photo Op: Twoson
th_gifts|Gift Hunt: Threed and Winters
th_photos|Photo Op: Threed and Winters
fs_gifts|Gift Hunt: Desert and Fourside
fs_photos|Photo Op: Desert and Fourside
su_gifts|Gift Hunt: Summers and Dalaam
su_photos|Photo Op: Summers and Dalaam
sc_gifts|Gift Hunt: Scaraba
sc_photos|Photo Op: Scaraba
te_gifts|Gift Hunt: Tenda and Below
te_photos|Photo Op: Stone Circle and Tenda
fi_gifts|Gift Hunt: The Final Journey
fi_allgifts|Treasure Hunter
fi_album|The Complete Album
fi_bestiary|Know Them All
th_truffle|One Man's Junk
te_saturn|A Gift from Mr. Saturn
te_gaia|Spare Parts
te_star|Star of the Show
te_holypan|Holy Cookware
te_kings|Royal Regalia
fi_earth|Last Chance Shopping
fi_ribbon|A Ghostly Gift
fi_pendants|Pendant Collector
)TITLES";

Guide::Guide() {
  std::istringstream in(kGuideData);
  std::string line, lastMain, prevStep;
  while (std::getline(in, line)) {
    if (line.size() < 3) continue;
    std::vector<std::string> f;
    std::stringstream ls(line);
    std::string part;
    while (std::getline(ls, part, '|')) f.push_back(part);
    if (f[0] == "C" && f.size() >= 3) ch_.push_back({f[1], f[2], {}});
    else if ((f[0] == "M" || f[0] == "S" || f[0] == "T") && f.size() >= 5 && !ch_.empty()) {
      Objective o;
      o.id = f[1];
      o.side = f[0] == "S";
      o.unlock = parseConds(f[2]);
      if (f[0] == "T") {   // a step of the main mission above it; by default it opens once the
        o.parent = lastMain;   // step before it is done (the first one: with the mission)
        if (o.unlock.empty()) o.unlock.push_back(prevStep.empty() ? Cond{"open", lastMain} : Cond{"after", prevStep});
        prevStep = o.id;
      } else if (f[0] == "M") { lastMain = o.id; prevStep.clear(); }
      o.done = parseConds(f[3]);
      o.text = f[4];
      if (f.size() > 5) o.hint = f[5];
      if (f.size() > 6) {   // destinations: x,y;x,y
        std::stringstream as(f[6]);
        std::string pt;
        while (std::getline(as, pt, ';')) {
          size_t k = pt.find(',');
          if (k != std::string::npos) o.at.push_back({std::atoi(pt.c_str()), std::atoi(pt.c_str() + k + 1)});
        }
      }
      for (auto* list : {&o.unlock, &o.done})
        for (auto& c : *list) if (c.kind == "text") phrases_.push_back(c.arg);
      ch_.back().objs.push_back(o);
    }
  }
  std::istringstream tin(kTitles);
  while (std::getline(tin, line)) {
    size_t k = line.find('|');
    if (k == std::string::npos) continue;
    std::string id = line.substr(0, k);
    for (auto& ch : ch_) for (auto& o : ch.objs) if (o.id == id) o.title = line.substr(k + 1);
  }
}

// Game text codes 0x50..0xAF map to ASCII (code - 0x30); everything but
// letters and digits is dropped so matching ignores spacing and punctuation.
void Guide::onTextChar(uint8_t code, Tracker& t) {
  if (code < 0x50 || code >= 0xB0) return;
  char ch = (char)(code - 0x30);
  if (!std::isalnum((unsigned char)ch)) return;
  recent_ += (char)std::tolower((unsigned char)ch);
  if (recent_.size() > 600) recent_.erase(0, recent_.size() - 300);
  for (auto& p : phrases_)
    if (recent_.size() >= p.size() && recent_.compare(recent_.size() - p.size(), p.size(), p) == 0 &&
        t.heard.insert(p).second)
      t.dirty = true;
}

// A counting condition: how much of it there is so far, and how much it needs (0: not counting).
std::pair<int, int> Guide::count(const Cond& c, const GameData& g, const Tracker& t) const {
  int need = std::atoi(c.arg.c_str());
  if (c.kind == "level") return {t.maxLevel, need};
  if (c.kind == "defeated") { int d, n; t.compendium(g, d, n); return {d, need}; }
  if (c.kind == "found") return {t.itemsHeldCount(g), need};
  if (c.kind == "melodies") {
    int n = 0;
    for (auto& p : t.heard) n += p.rfind("recordedthemelodyof", 0) == 0;
    return {n, need};
  }
  if (c.kind == "flags") {
    int have = 0, all = 0;
    std::stringstream ss(c.arg);
    std::string f;
    while (std::getline(ss, f, ',')) { all++; have += g.eventFlag((int)std::strtol(f.c_str(), nullptr, 16)); }
    return {have, all};
  }
  if (c.kind == "compendium") { int d, n; t.compendium(g, d, n); return {d, n}; }
  if (c.kind == "items") {
    int have = 0, all = 0;
    std::stringstream ss(c.arg);
    std::string nm;
    while (std::getline(ss, nm, ',')) { all++; int id = g.findItem(nm); have += id > 0 && t.itemsHeld[id]; }
    return {have, all};
  }
  if (c.kind == "photos") {
    int n = 0;
    for (auto& p : g.photoSpots()) n += g.eventFlag(p.flag);
    return {n, need};
  }
  return {0, 0};
}

std::pair<int, int> Guide::progress(const Objective& o, const GameData& g, const Tracker& t) const {
  for (auto& c : o.done) {
    auto p = count(c, g, t);
    if (p.second > 0) return {std::min(p.first, p.second), p.second};
  }
  return {0, 0};
}

bool Guide::holds(const Cond& c, const GameData& g, const Tracker& t) const {
  if (c.kind == "start") return true;
  if (c.kind == "flags" || c.kind == "photos" || c.kind == "items" || c.kind == "compendium") { auto p = count(c, g, t); return p.second > 0 && p.first >= p.second; }
  if (c.kind == "after") return t.done.count(c.arg) || t.unticked.count(c.arg);   // (unticked: done in the game)
  if (c.kind == "text") return t.heard.count(c.arg) > 0;
  if (c.kind == "item") { int id = g.findItem(c.arg); return id > 0 && t.itemsHeld[id]; }
  if (c.kind == "party") { int id = std::atoi(c.arg.c_str()); return id > 0 && id < 8 && t.membersJoined[id]; }
  if (c.kind == "open") return t.unlocked.count(c.arg) > 0;
  if (c.kind == "beat" || c.kind == "met") {   // any enemy entry of that name (bosses have several)
    for (int i = 1; i < kNumEnemies; i++) {
      if (g.enemyName(i) != c.arg) continue;
      if (c.kind == "beat" ? (bool)t.enemiesSeen[i] : t.fought.count(i) > 0) return true;
    }
    return false;
  }
  if (c.kind == "level") return t.maxLevel >= std::atoi(c.arg.c_str());
  if (c.kind == "defeated") { int d, n; t.compendium(g, d, n); return d >= std::atoi(c.arg.c_str()); }
  if (c.kind == "found") return t.itemsHeldCount(g) >= std::atoi(c.arg.c_str());
  if (c.kind == "melodies") {
    int n = 0;
    for (auto& p : t.heard) n += p.rfind("recordedthemelodyof", 0) == 0;
    return n >= std::atoi(c.arg.c_str());
  }
  return false;
}

bool Guide::unlockHolds(const Objective& o, const GameData& g, const Tracker& t) const {
  for (auto& c : o.unlock) if (holds(c, g, t)) return true;
  // finishing a mission proves it was given, even if its trigger was missed
  for (auto& c : o.done)
    if ((c.kind == "text" || c.kind == "item" || c.kind == "party" || c.kind == "beat" || c.kind == "met") && holds(c, g, t)) return true;
  return false;
}

bool Guide::finishHolds(const Objective& o, const GameData& g, const Tracker& t) const {
  for (auto& c : o.done) if (holds(c, g, t)) return true;
  if (!o.step() && !o.side && o.done.empty()) {   // a main mission made of steps: all of them done
    auto st = steps(o.id);
    if (!st.empty()) {
      bool all = true;
      for (auto* s : st) all = all && t.done.count(s->id);
      if (all) return true;
    }
  }
  // a step of a mission the game finished is behind you too (not one ticked by hand: its
  // card shows the steps ticked, and unticking it must not find them all closed)
  return o.step() && t.done.count(o.parent) && !t.ticked.count(o.parent);
}

void Guide::setTicked(const Objective& o, bool on, const GameData& g, Tracker& t) const {
  t.dirty = true;
  if (on) {
    t.done.insert(o.id);
    t.ticked.insert(o.id);
    t.unticked.erase(o.id);
    return;
  }
  t.done.erase(o.id);
  t.ticked.erase(o.id);
  // Its steps that only closed because the mission did (the game has not done them)
  for (auto* s : steps(o.id)) {
    if (!t.done.count(s->id) || t.ticked.count(s->id)) continue;
    bool own = false;
    for (auto& c : s->done) own = own || holds(c, g, t);
    if (!own) t.done.erase(s->id);
  }
  // If the game itself has finished it, what came after it stays: the player only wants
  // this one shown as open. Otherwise it was a tick by hand (perhaps a slip), and the
  // missions and steps that opened only through it (after:/open:) close again, in a
  // chain, while nothing the game knows opens them and they are not done.
  if (finishHolds(o, g, t)) { t.unticked.insert(o.id); return; }   // kept open by evaluate()
  for (bool again = true; again;) {
    again = false;
    for (auto& ch : ch_)
      for (auto& p : ch.objs) {
        if (!t.unlocked.count(p.id) || t.done.count(p.id)) continue;
        bool chained = false;
        for (auto& c : p.unlock) chained = chained || c.kind == "after" || c.kind == "open";
        if (!chained || unlockHolds(p, g, t)) continue;
        t.unlocked.erase(p.id);
        again = true;
      }
  }
}

std::vector<GuideEvent> Guide::evaluate(const GameData& g, Tracker& t) const {
  std::vector<GuideEvent> ev;
  // A melody in the Sound Stone: the game sets a flag as it prints "recorded the melody
  // of ..." (its text scripts, 04 xx xx right after). Count the flag as that text, so a
  // save the companion did not watch (imported) shows its melodies and missions.
  static const struct { int flag; const char* text; } kMelody[] = {
      {0xb6, "the Giant Step"}, {0xb7, "the Lilliput Steps"}, {0xb8, "the Rainy Circle"}, {0xb9, "the Milky Well"},
      {0xba, "Magnet Hill"}, {0xbb, "the Pink Cloud"}, {0xbc, "Lumine Hall"}, {0xbd, "the Fire Spring"}};
  for (auto& m : kMelody)
    if (g.eventFlag(m.flag) && t.heard.insert(norm(std::string("recorded the melody of ") + m.text)).second) t.dirty = true;
  if (t.catchUp) catchUp(g, t);
  // Repeat so chains (done -> after: -> unlock) settle in one call.
  for (int pass = 0; pass < 8; pass++) {
    bool changed = false;
    for (size_t ci = 0; ci < ch_.size(); ci++)
      for (size_t oi = 0; oi < ch_[ci].objs.size(); oi++) {
        const Objective& o = ch_[ci].objs[oi];
        if (!t.unlocked.count(o.id)) {
          if (!unlockHolds(o, g, t)) continue;
          t.unlocked.insert(o.id);
          ev.push_back({GuideEvent::Unlocked, &o});
          changed = true;
          // Progress implies the story before it is behind you: close earlier
          // main missions that have no signal of their own.
          // (A main mission with steps closes this way only once a later chapter begins.)
          if (!o.side && !o.step())
            for (size_t cj = 0; cj <= ci; cj++)
              for (size_t oj = 0; oj < ch_[cj].objs.size() && (cj < ci || oj < oi); oj++) {
                const Objective& p = ch_[cj].objs[oj];
                if (p.side || p.step() || !p.done.empty() || !t.unlocked.count(p.id) || t.unticked.count(p.id)) continue;
                if (!steps(p.id).empty() && cj == ci) continue;
                if (t.done.insert(p.id).second) ev.push_back({GuideEvent::Completed, &p});
              }
        }
        if (t.unlocked.count(o.id) && !t.done.count(o.id)) {
          bool fin = finishHolds(o, g, t);
          // Unticked by hand: kept open while the game says it is done; once it no longer
          // does, the mark goes and the mission closes the usual way again later.
          if (t.unticked.count(o.id)) {
            if (fin) continue;
            t.unticked.erase(o.id);
            t.dirty = true;
          }
          if (fin) { t.done.insert(o.id); ev.push_back({GuideEvent::Completed, &o}); changed = true; }
        }
      }
    if (!changed) break;
  }
  if (!ev.empty()) t.dirty = true;
  if (t.catchUp) { catchUp(g, t); ev.clear(); }   // (no pop-ups for a whole story at once)
  return ev;
}

void Guide::catchUp(const GameData& g, Tracker& t) const {
  // What is done proves what it needed: a mission opened after another (after:, steps in
  // order too) means that one was finished, and opened (open:) means given. Closing a
  // "beat" step this way counts the boss as beaten. Ticks by hand prove nothing.
  for (bool again = true; again;) {
    again = false;
    for (auto& ch : ch_)
      for (auto& o : ch.objs) {
        if (!t.done.count(o.id) || t.ticked.count(o.id)) continue;
        for (auto& c : o.unlock) {
          if (c.kind != "after" && c.kind != "open") continue;
          if (t.unlocked.insert(c.arg).second) again = true;
          if (c.kind == "after" && !t.unticked.count(c.arg) && t.done.insert(c.arg).second) {
            again = true;
            for (auto& ch2 : ch_)
              for (auto& p : ch2.objs)
                if (p.id == c.arg)
                  for (auto& d : p.done)
                    if (d.kind == "beat")
                      for (int i = 1; i < kNumEnemies; i++)
                        if (g.enemyName(i) == d.arg) { t.enemiesSeen.set(i); break; }
          }
        }
      }
  }
  t.dirty = true;
}

bool Guide::chapterVisible(int i, const Tracker& t) const {
  if (i < 0 || i >= (int)ch_.size()) return false;
  for (auto& o : ch_[i].objs) if (t.unlocked.count(o.id)) return true;
  return false;
}

int Guide::currentChapter(const Tracker& t) const {
  int last = 0;
  for (size_t i = 0; i < ch_.size(); i++) if (chapterVisible((int)i, t)) last = (int)i;
  return last;
}

const Objective* Guide::nextMain(const Tracker& t) const {
  for (auto& c : ch_)
    for (auto& o : c.objs)
      if (!o.side && !o.step() && t.unlocked.count(o.id) && !t.done.count(o.id)) return &o;
  return nullptr;
}

std::vector<const Objective*> Guide::steps(const std::string& mainId) const {
  std::vector<const Objective*> v;
  for (auto& c : ch_)
    for (auto& o : c.objs)
      if (o.parent == mainId) v.push_back(&o);
  return v;
}

const Objective* Guide::currentStep(const std::string& mainId, const Tracker& t) const {
  for (auto* s : steps(mainId))
    if (t.unlocked.count(s->id) && !t.done.count(s->id)) return s;
  return nullptr;
}

void Guide::counts(const Tracker& t, int& md, int& mt, int& sd, int& st) const {
  md = mt = sd = st = 0;
  for (auto& c : ch_)
    for (auto& o : c.objs) {
      if (o.step()) continue;   // steps count towards their mission
      bool d = t.done.count(o.id);
      if (o.side) { st++; sd += d; } else { mt++; md += d; }
    }
}

std::vector<std::string> Guide::unknownItems(const GameData& g) const {
  std::vector<std::string> bad;
  for (auto& c : ch_) for (auto& o : c.objs) if (!o.step() && o.title.empty()) bad.push_back("no title: " + o.id);
  for (auto& c : ch_)
    for (auto& o : c.objs)
      for (auto* list : {&o.unlock, &o.done})
        for (auto& cd : *list)
          if (cd.kind == "item" && g.findItem(cd.arg) < 0) bad.push_back(cd.arg);
          else if (cd.kind == "items") {
            std::stringstream ss(cd.arg);
            std::string nm;
            while (std::getline(ss, nm, ',')) if (g.findItem(nm) < 0) bad.push_back(nm);
          }
  return bad;
}

}  // namespace ebt

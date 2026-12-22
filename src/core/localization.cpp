// SPDX-License-Identifier: GPL-3.0-or-later
// core/localization.cpp - see localization.h
#include "core/localization.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"

#include <algorithm>
#include <cctype>

namespace reborn {

namespace {

/// Texts Reborn shows that the original's .lcl does not have, in German (Latin-1, like the game's files).
const std::vector<std::pair<const char*, const char*>>& RebornGerman() {
    static const std::vector<std::pair<const char*, const char*>> texts = {
        {"Collected %1", "%1 eingesammelt"},
        {"Can't get to the store manager", "Komme nicht zum Ladenbesitzer"},
        {"Kind", "Art"},
        {"skeleton", "Skelett"},   // milestone V.2: the gallery's Skinned test
        {"%1 / %2 back", "%1 / %2 hinten"},
        {"Customers spend", "Kunden geben aus"},
        {"Customers", "Kunden"},
        {"none - makes no money", "keine - bringt kein Geld"},
        {"Owner", "Besitzer"},
        {"Extorted by", "Erpresst von"},
        {"Take over", "\xDC" "bernehmen"},
        {"not possible", "nicht m\xF6glich"},
        {"nobody", "niemand"},
        {"Made (10 min)", "Eingenommen (10 Min.)"},
        {"%1   (%2 customers)", "%1   (%2 Kunden)"},
        {"Muscle", "Schl\xE4ger"},
        {"%1 men", "%1 Mann"},
        {"%1 man", "%1 Mann"},
        {"To collect", "Abzuholen"},
        {"%1  - send a man in", "%1  - schicken Sie einen Mann hinein"},
        {"Right click the store manager with your men to deal with him", "Rechtsklick mit Ihren Leuten auf den Ladenbesitzer, um mit ihm zu verhandeln"},
        {"Nobody here to deal with", "Hier gibt es niemanden zum Verhandeln"},
        {"Store Manager", "Ladenbesitzer"},
        {"The store manager of the %1 refuses - his muscle attacks!", "Der Ladenbesitzer (%1) weigert sich - seine Schl\xE4ger greifen an!"},
        {"\"Alright, alright! 25% - you'll get it.\"  %1 pays you now", "\"Schon gut, schon gut! 25% - ihr kriegt es.\"  %1 zahlt jetzt an Sie"},
        {"You are a partner in the %1 now (50%)", "Sie sind jetzt Teilhaber: %1 (50%)"},
        {"25% of the takings", "25% der Einnahmen"},
        {"YOURS", "IHRES"},
        {"NOT POSSIBLE", "NICHT M\xD6GLICH"},
        {"%1 - too much", "%1 - zu teuer"},
        {"BUY WEAPONS", "WAFFEN KAUFEN"},
        {"Never mind, I'm leaving!", "Schon gut, ich gehe!"},
        {"%1 is out of ammunition!", "%1 hat keine Munition mehr!"},
        {"FOR HIRE %1", "ZU ANHEUERN %1"},
        {"Hire %1 - Cost: %2", "%1 anheuern - Kosten: %2"},
        {"%1 hit points, upkeep %2 food, %3 liquor.", "%1 Trefferpunkte, Unterhalt %2 Essen, %3 Alkohol."},
        {"%1 hit points, upkeep %2 food.", "%1 Trefferpunkte, Unterhalt %2 Essen."},
        {"Specialists: %1 of %2.", "Spezialisten: %1 von %2."},
        {"Your men: %1 of %2.", "Ihre M\xE4nner: %1 von %2."},
        {"Your leaders cannot lead more men.", "Ihre Anf\xFChrer k\xF6nnen nicht mehr M\xE4nner f\xFChren."},
        {"Not enough money.", "Nicht genug Geld."},
        {"HIRE", "ANHEUERN"},
        {"NOT NOW", "JETZT NICHT"},
        {"ACCEPT", "ANNEHMEN"},
        {"%1 joins your gang", "%1 schlie\xDFt sich Ihrer Gang an"},
        {"Hold fire", "Feuer einstellen"},
        {"Safehouse", "Unterschlupf"},
        {"Your safehouses are open again", "Ihre Unterschl\xFCpfe sind wieder offen"},
        {"To the mattresses: your safehouses are locked", "Auf die Matratzen: Ihre Unterschl\xFCpfe sind verriegelt"},
        {"Click the man to put out a contract on", "Klicken Sie den Mann an, auf den ein Kopfgeld ausgesetzt wird"},
        {"No contract put out", "Kein Kopfgeld ausgesetzt"},
        {"A contract is put out on a man of another family", "Kopfgeld gibt es nur auf M\xE4nner einer anderen Familie"},
        {"He already has a contract on him", "Auf ihn ist schon ein Kopfgeld ausgesetzt"},
        {"A contract of %1 is out on %2", "Auf %2 sind %1 Kopfgeld ausgesetzt"},
        {"Auto attack", "Selbst angreifen"},
        // the favour's five variants: %1 = what he will become (Gunman), %2 = the English article, %3 = seconds
        {"%2 %1 asks for a favour", "Ein %1 bittet um einen Gefallen"},
        {"Kill one or two men of another family for him within %3 s, and he joins your gang for nothing.",
         "Erledigen Sie f\xFCr ihn binnen %3 s ein, zwei M\xE4nner einer anderen Familie, und er schlie\xDFt sich Ihrer Gang umsonst an."},
        {"%2 %1 wants a word with you", "Ein %1 m\xF6" "chte ein Wort mit Ihnen reden"},
        {"He has trouble with another family. Take out one or two of their men within %3 s and he works for you, free of charge.",
         "Er hat \xC4rger mit einer anderen Familie. Schalten Sie binnen %3 s einen oder zwei ihrer M\xE4nner aus, und er arbeitet umsonst f\xFCr Sie."},
        {"%2 %1 begs for your help", "Ein %1 bittet Sie um Hilfe"},
        {"Do him a good turn: put one or two men of another family in the ground within %3 s. Then he is yours, no pay.",
         "Tun Sie ihm einen Gefallen: Schicken Sie binnen %3 s ein, zwei M\xE4nner einer anderen Familie unter die Erde. Dann geh\xF6rt er Ihnen, ohne Lohn."},
        {"%2 %1 needs a friend", "Ein %1 braucht einen Freund"},
        {"Somebody from another family has crossed him. Settle with one or two of them within %3 s and he joins your gang for free.",
         "Jemand aus einer anderen Familie hat ihn hintergangen. Rechnen Sie binnen %3 s mit einem oder zwei von ihnen ab, und er schlie\xDFt sich Ihrer Gang kostenlos an."},
        {"%2 %1 offers you a deal", "Ein %1 bietet Ihnen einen Handel an"},
        {"A favour for a favour: finish off one or two men of another family within %3 s, and he joins your gang without asking a cent.",
         "Eine Hand w\xE4scht die andere: Erledigen Sie binnen %3 s ein, zwei M\xE4nner einer anderen Familie, und er schlie\xDFt sich Ihrer Gang an, ohne einen Cent zu verlangen."},
        {"Kill the marked man within %1 seconds", "Erledigen Sie den markierten Mann binnen %1 Sekunden"},
        {"Kill the %2 marked men within %1 seconds", "Erledigen Sie die %2 markierten M\xE4nner binnen %1 Sekunden"},
        {"%1 returns the favour and joins your gang", "%1 revanchiert sich und schlie\xDFt sich Ihrer Gang an"},
        {"The favour was not done in time", "Der Gefallen wurde nicht rechtzeitig erledigt"},
        {"Nobody here can use the weapons sold here.", "Niemand hier kann die Waffen benutzen, die es hier gibt."},
        {"Your money", "Ihr Geld"},
        {"Damage %1   Range %2 m   Magazine %3", "Schaden %1   Reichweite %2 m   Magazin %3"},
        {"Damage %1   close combat", "Schaden %1   Nahkampf"},
        {"Bought", "Gekauft"},
        {"Used by %1", "Benutzt von %1"},
        {"Family stock: %1 rounds", "Vorrat der Familie: %1 Schuss"},
        {"BUY", "KAUFEN"},
        {"%1 man takes the %2", "%1 Mann nimmt %2"},
        {"%1 men take the %2", "%1 Mann nehmen %2"},
        {"AMMO +%1  %2", "MUNITION +%1  %2"},
        {"Ammunition delivered: %1 rounds", "Munition geliefert: %1 Schuss"},
        {"EXIT", "VERLASSEN"},
        {"Primary attack", "Hauptangriff"},
        {"Click the target", "Klicken Sie auf das Ziel"},
        {"Reloaded", "Nachgeladen"},
        {"%1 men reloaded", "%1 Mann nachgeladen"},
        {"parked - nobody inside", "geparkt - niemand drin"},
        {"driving", "f\xE4hrt"},
        {"waiting", "wartet"},
        {"[%1] Get out", "[%1] Aussteigen"},
        {"Safehouse", "Unterschlupf"},
        {"Restaurant", "Restaurant"},
        {"Factory", "Fabrik"},
        {"Church", "Kirche"},
        {"Residential", "Wohnhaus"},
        {"Arms dealer", "Waffenh\xE4ndler"},
        {"Demolished", "Abgerissen"},
        {"Police station", "Polizeirevier"},
        {"Bank", "Bank"},
        {"Museum", "Museum"},
        {"Parking", "Parkplatz"},
        {"Business", "Gesch\xE4" "ft"},
        {"%1 gets into the %2", "%1 steigt in den %2"},
        {"%1 is down!", "%1 ist am Boden!"},
        {"Using a medikit", "Medikit wird benutzt"},
        {"PAUSED  -  P to go on", "PAUSE  -  P setzt fort"},
        {"Normal bullets", "Normale Kugeln"},
        {"The view turns with the car", "Die Ansicht dreht sich mit dem Wagen"},
        {"The view stays", "Die Ansicht bleibt stehen"},
        {"Car driving", "Autofahren"},
        {"W A S D keys", "Tasten W A S D"},
        {"Click", "Klick"},
        {"Run people over", "Leute \xFC" "berfahren"},
        {"Not your men", "Nicht die eigenen"},
        {"Everybody", "Alle"},
        {"Drive-by shooting", "Aus dem Auto schie\xDF" "en"},
        {"Dum-dum bullets", "Dumdum-Geschosse"},
        {"Explosive bullets", "Explosivgeschosse"},
        {"Special bullets used up - back to normal bullets", "Spezialmunition verbraucht - wieder normale Kugeln"},
        {"Group %1: %2 men", "Gruppe %1: %2 Mann"},
        {"KEYS AND MOUSE", "TASTEN UND MAUS"},
        {"GENERAL KEYS", "ALLGEMEINE TASTEN"},
        {"MEN", "M\xC4" "NNER"},
        {"CARS", "AUTOS"},
        {"Scroll up", "Nach oben scrollen"},
        {"Scroll down", "Nach unten scrollen"},
        {"Scroll left", "Nach links scrollen"},
        {"Scroll right", "Nach rechts scrollen"},
        {"Turn the view clockwise", "Ansicht im Uhrzeigersinn drehen"},
        {"Turn the view anticlockwise", "Ansicht gegen den Uhrzeigersinn drehen"},
        {"Bullet type", "Munitionsart"},
        {"Boss details", "Boss-Details"},
        {"Go to the last event", "Zum letzten Ereignis"},
        {"Go to the safehouse", "Zum Unterschlupf"},
        {"City map", "Stadtplan"},
        {"Yours", "Ihre"},
        {"You", "Sie"},
        {"Free", "Frei"},
        {"Police", "Polizei"},
        {"Nobody", "Niemand"},
        {"Owner: %1", "Besitzer: %1"},
        {"Extorted by: %1", "Erpresst von: %1"},
        {"Takings: $%1", "Einnahmen: $%1"},
        {"Your men there: %1", "Ihre M\xE4nner dort: %1"},
        {"Wheel: zoom  -  drag: move the map  -  click: look there, on a man: select him (Shift: add)  -  "
         "right click: orders  -  %1 / Esc: close",
         "Mausrad: Zoom  -  Ziehen: Karte verschieben  -  Klick: dorthin sehen, auf einen Mann: ausw\xE4hlen "
         "(Umschalt: dazu)  -  Rechtsklick: Befehle  -  %1 / Esc: schlie\xDF" "en"},
        // T.2: orders over the map
        {"Select your men first", "W\xE4hlen Sie zuerst Ihre M\xE4nner aus"},
        {"Patrol stop %1 - right click the next one", "Patrouillenpunkt %1 - Rechtsklick auf den n\xE4" "chsten"},
        {"%1 men patrol %2 stops", "%1 M\xE4nner patrouillieren %2 Punkte"},
        {"%1 men guard %2", "%1 M\xE4nner bewachen %2"},
        {"One man guards %1", "Ein Mann bewacht %1"},
        {"One man patrols %1 stops", "Ein Mann patrouilliert %1 Punkte"},
        {"Reinforcements on the way to %1", "Verst\xE4rkung unterwegs zu %1"},
        {"Go there", "Dorthin gehen"},
        {"Guard", "Bewachen"},
        {"Patrol: add a stop", "Patrouille: Punkt hinzuf\xFCgen"},
        {"Patrol: last stop, start", "Patrouille: letzter Punkt, los"},
        {"Patrol: forget the stops", "Patrouille: Punkte verwerfen"},
        {"Here", "Hier"},
        {"Guards: %1 of %2", "Wachen: %1 von %2"},
        {"Guards: %1", "Wachen: %1"},
        {"Drag the world (hold)", "Welt ziehen (halten)"},
        {"Turn the world (hold)", "Welt drehen (halten)"},
        // T.8: smaller wishes - alerts, stances, health bars, tooltips, the police
        {"Alert history", "Alarmliste"},
        {"Turn the world, all health bars (hold)", "Welt drehen, alle Lebensbalken (halten)"},
        {"Stance", "Haltung"},
        {"Stance: %1", "Haltung: %1"},
        {"normal", "normal"},
        {"aggressive", "aggressiv"},
        {"defensive", "defensiv"},
        {"Stance: normal - fights who comes within reach, stays where he is [%1]: the next stance",
         "Haltung: normal - k\xE4mpft gegen jeden in Reichweite, bleibt, wo er ist [%1]: die n\xE4" "chste Haltung"},
        {"Stance: aggressive - goes after every enemy he sees [%1]: the next stance",
         "Haltung: aggressiv - geht auf jeden Feind los, den er sieht [%1]: die n\xE4" "chste Haltung"},
        {"Stance: defensive - goes after attackers near where he was put, then back [%1]: the next stance",
         "Haltung: defensiv - geht auf Angreifer nahe seinem Posten los, dann zur\xFC" "ck [%1]: die n\xE4" "chste Haltung"},
        {"Medikit by himself below %1 health", "Medikit von selbst unter %1 Gesundheit"},
        {"Medikit by himself: off", "Medikit von selbst: aus"},
        {"Medikit by himself below %1 health - click: change", "Medikit von selbst unter %1 Gesundheit - Klick: \xE4ndern"},
        {"Medikit by himself: off - click: on", "Medikit von selbst: aus - Klick: an"},
        {"Attack: click the target", "Angriff: Ziel anklicken"},
        {"Your family's money", "Das Geld Ihrer Familie"},
        {"Medikits: 30 health each (F1)", "Medikits: je 30 Gesundheit (F1)"},
        {"Explosives: bombs and grenades", "Sprengstoff: Bomben und Granaten"},
        {"Chemicals: gas and poison", "Chemikalien: Gas und Gift"},
        {"Normal bullets - click: your men fire these", "Normale Kugeln - Klick: Ihre M\xE4nner schie\xDF" "en diese"},
        {"Dum-dum bullets: x 1.5 damage - click: your men fire these",
         "Dumdum-Geschosse: x 1,5 Schaden - Klick: Ihre M\xE4nner schie\xDF" "en diese"},
        {"Explosive bullets: x 2 damage - click: your men fire these",
         "Explosivgeschosse: x 2 Schaden - Klick: Ihre M\xE4nner schie\xDF" "en diese"},
        {"The city around the camera - click: the camera goes there", "Die Stadt um die Kamera - Klick: die Kamera f\xE4hrt dorthin"},
        {"The last alerts [%1] - click one: the camera goes there",
         "Die letzten Alarme [%1] - Klick auf einen: die Kamera f\xE4hrt dorthin"},
        {"The last alerts", "Die letzten Alarme"},
        {"No alerts yet", "Noch keine Alarme"},
        {"Alert", "Alarm"},
        {"near %1", "bei %1"},
        {"%1 is under attack!", "%1 wird angegriffen!"},
        {"a business's muscle", "Schl\xE4ger eines Gesch\xE4" "fts"},
        {"Health %1 / %2", "Gesundheit %1 / %2"},
        {"Police: your family is wanted %1 of 999 - at each look a cop near your men goes after them with %2 % (it falls "
         "by 1 a second)",
         "Polizei: Ihre Familie wird mit %1 von 999 gesucht - bei jedem Blick geht ein Polizist nahe Ihren M\xE4nnern mit "
         "%2 % auf sie los (sinkt um 1 pro Sekunde)"},
        {"Others: %1", "Andere: %1"},
        {"Your boss - click: call him", "Ihr Boss - Klick: ihn anrufen"},
        {"family %1", "Familie %1"},
        {"Force attack (hold)", "Angriff erzwingen (halten)"},
        {"Add to selection (hold)", "Zur Auswahl hinzuf\xFC" "gen (halten)"},
        {"Crouch / stand", "Hocken / stehen"},
        {"Second weapon", "Zweitwaffe"},
        {"View turns with the car", "Ansicht dreht mit dem Wagen"},
        {"W A S D with men selected", "W A S D mit M\xE4" "nnern"},
        {"Scroll", "Scrollen"},
        {"Turn them", "Sie drehen"},
        {"Drag speed (Space)", "Ziehtempo (Leertaste)"},
        {"Turn speed (Alt, right drag)", "Drehtempo (Alt, rechts ziehen)"},
        {"Invert turning", "Drehen umkehren"},
        {"Press a key - Esc keeps it", "Taste dr\xFC" "cken - Esc beh\xE4" "lt die alte"},
        {"Fixed: arrows scroll, 0 - 9 select a group (Ctrl + number: make one),",
         "Fest: Pfeile scrollen, 0 - 9 w\xE4" "hlen eine Gruppe (Strg + Zahl: bilden),"},
        {"F1 - F4 the function bar, F6 quick save, F9 quick load, Esc the menu",
         "F1 - F4 die Funktionsleiste, F6 Schnellspeichern, F9 Schnellladen, Esc das Men\xFC"},
        {"Left Alt", "Alt links"},
        {"Left Ctrl", "Strg links"},
        {"Left Shift", "Umschalt links"},
        {"Right Alt", "Alt Gr"},
        {"Right Ctrl", "Strg rechts"},
        {"Right Shift", "Umschalt rechts"},
        {"Space", "Leertaste"},
        {"None", "Keine"},
        {"%1 men use medikits", "%1 Mann benutzen Medikits"},
        {"Nobody selected is hurt", "Niemand der Ausgew\xE4hlten ist verletzt"},
        {"No medikits left", "Keine Medikits mehr"},
        {"%1  (not your unit)", "%1  (nicht Ihr Mann)"},
        {"Vehicle: %1 - right click a street to drive there", "Fahrzeug: %1 - Rechtsklick auf eine Stra\xDF" "e, um dorthin zu fahren"},
        {"%1 units selected", "%1 Mann ausgew\xE4hlt"},
        {"Attack %1!", "Greift %1 an!"},
        {"Go and talk to the store manager", "Geht und redet mit dem Ladenbesitzer"},
        {"Take that car!", "Nehmt das Auto!"},
        {"Get in the car!", "Steigt ins Auto!"},
        {"Nobody is in the car - select your men and right click the car", "Niemand sitzt im Auto - w\xE4hlen Sie Ihre Leute und klicken Sie mit rechts auf das Auto"},
        {"Can't go there", "Da kommen wir nicht hin"},
        {"Everybody out", "Alle aussteigen"},
        {"Do not disturb!", "Bitte nicht st\xF6ren!"},
        {"Fist", "Faust"},
        {"Kills", "Get\xF6tete"},
        {"Answer the phone", "Telefon abnehmen"},
        {"Your telephone", "Ihr Telefon"},
        {"Easy campaign", "Leichte Kampagne"},
        {"Your family is most wanted - cops near your men will come after them!",
         "Ihre Familie wird gesucht - Polizisten in der N\xe4he Ihrer M\xe4nner gehen auf sie los!"},
        {"The police have an eye on your family.", "Die Polizei hat ein Auge auf Ihre Familie geworfen."},
        {"Normal campaign", "Normale Kampagne"},
        {"Hard campaign", "Schwere Kampagne"},
        {"Hang up", "Auflegen"},
        {"Your family", "Ihre Familie"},
        {"Rivals", "Rivalen"},
        {"Family", "Familie"},
        {"The boss", "Der Boss"},
        {"You call %1", "Sie rufen %1 an"},
        {"Go and talk to %1", "Geht und redet mit %1"},
        {"%1 has nothing for you right now", "%1 hat gerade nichts f\xFCr Sie"},
        {"SAFEHOUSE LOST", "UNTERSCHLUPF VERLOREN"},
        {"LATER", "SP\xC4TER"},
        {"CHAPTER COMPLETE", "KAPITEL ABGESCHLOSSEN"},
        {"CHAPTER LOST", "KAPITEL VERLOREN"},
        {"CLICK TO RETURN TO THE MENU", "KLICKEN, UM ZUM MEN\xDC ZUR\xDC" "CKZUKEHREN"},
        {"CLICK TO CONTINUE", "KLICKEN ZUM FORTFAHREN"},
        {"Answer the telephone first.", "Gehen Sie zuerst ans Telefon."},
        {"%1 is dead!", "%1 ist tot!"},
        {"%1's family is gone!", "Die Familie %1 ist am Ende!"},
        {"The whole gang is dead.", "Die ganze Gang ist tot."},
        {"The mission is over.", "Die Mission ist vorbei."},
        {"You cannot save during a cutscene.", "W\xE4hrend einer Zwischensequenz kann nicht gespeichert werden."},
        {"Well done.", "Gut gemacht."},
        {"Better luck next time.", "Mehr Gl\xFC" "ck beim n\xE4" "chsten Mal."},
        {"MISSION COMPLETE", "MISSION ERF\xDCLLT"},
        {"MISSION FAILED", "MISSION GESCHEITERT"},
        {"SPACE: skip", "LEERTASTE: \xFC" "berspringen"},
        {"Cinematic scenarios cannot be saved.", "Zwischensequenzen k\xF6nnen nicht gespeichert werden."},
        {"Your turn - the gang is yours", "Sie sind dran - die Gang geh\xF6rt Ihnen"},
        {"You cannot save right now.", "Sie k\xF6nnen gerade nicht speichern."},
        {"This scenario cannot be saved.", "Dieses Szenario kann nicht gespeichert werden."},
        {"Only your capo can do that - select him", "Das kann nur Ihr Capo - w\xE4hlen Sie ihn aus"},
        {"To the priest!", "Zum Priester!"},
        {"Home to the safehouse...", "Nach Hause in den Unterschlupf..."},
        {"Go and talk to her", "Gehen Sie hin und sprechen Sie mit ihr"},
        {"Get married", "Heiraten"},
        {"Have a child", "Ein Kind bekommen"},
        {"She is gone.", "Sie ist weg."},
        {"You already have a wife!", "Sie haben schon eine Frau!"},
        {"You are already engaged!", "Sie sind schon verlobt!"},
        {"Your capo must talk to her himself.", "Ihr Capo muss selbst mit ihr reden."},
        {"You need a fiancee first - find a beauty in the streets.", "Sie brauchen zuerst eine Verlobte - suchen Sie eine Sch\xF6nheit auf den Stra\xDF" "en."},
        {"You are already married.", "Sie sind schon verheiratet."},
        {"The priest is busy.", "Der Priester ist besch\xE4" "ftigt."},
        {"Your fiancee must be with you.", "Ihre Verlobte muss bei Ihnen sein."},
        {"Only the boss of the family can have children.", "Nur der Boss der Familie kann Kinder haben."},
        {"You already have a child to look after.", "Sie haben schon ein Kind, um das Sie sich k\xFCmmern m\xFCssen."},
        {"You need a safehouse for your family.", "Sie brauchen einen Unterschlupf f\xFCr Ihre Familie."},
        {"Can't get to the priest.", "Komme nicht zum Priester."},
        {"%1 has grown up and leads men for the family!", "%1 ist erwachsen und f\xFChrt M\xE4nner f\xFCr die Familie!"},
        {"Your wife has been killed!", "Ihre Frau wurde get\xF6tet!"},
        {"Your fiancee has been killed!", "Ihre Verlobte wurde get\xF6tet!"},
        {"Your child has been killed!", "Ihr Kind wurde get\xF6tet!"},
        {"Fiancee", "Verlobte"},
        {"Wife", "Ehefrau"},
        {"Game loaded", "Spiel geladen"},
        {"CREATE PROFILE", "PROFIL ERSTELLEN"},
        {"Conquests: %1 / %2", "Eroberungen: %1 / %2"},
        {"Difficulty: %1", "Schwierigkeit: %1"},
        {"Played: %1", "Gespielt: %1"},
        {"Create a profile to play the campaign. Your progress and saved games are kept with it.", "Erstellen Sie ein Profil, um die Kampagne zu spielen. Ihr Fortschritt und Ihre Spielst\xE4nde werden darin gespeichert."},
        {"Campaign: %1 of %2 chapters", "Kampagne: %1 von %2 Kapiteln"},
        {"%1  -  %2  -  %3 / %4 chapters", "%1  -  %2  -  %3 / %4 Kapitel"},
        {"Saved games: %1", "Spielst\xE4nde: %1"},
        {"CAMPAIGN", "KAMPAGNE"},
        {"LOAD GAME", "SPIEL LADEN"},
        {"DELETE", "L\xD6SCHEN"},
        {"Delete the profile %1 with all its saved games? This cannot be undone.", "Das Profil %1 mit allen Spielst\xE4nden l\xF6schen? Das kann nicht r\xFC" "ckg\xE4ngig gemacht werden."},
        {"Profile deleted", "Profil gel\xF6scht"},
        {"BACK", "ZUR\xDC" "CK"},
        {"Welcome, %1", "Willkommen, %1"},
        {"NAME", "NAME"},
        {"PORTRAIT", "PORTR\xC4T"},
        {"DIFFICULTY", "SCHWIERIGKEIT"},
        {"Difficulty", "Schwierigkeit"},
        {"Easy", "Leicht"},
        {"Normal", "Normal"},
        {"Hard", "Schwer"},
        {"Your gang takes less damage, enemies go down faster.", "Ihre Gang nimmt weniger Schaden, Gegner gehen schneller zu Boden."},
        {"Your gang takes more damage, enemies are tougher.", "Ihre Gang nimmt mehr Schaden, Gegner sind z\xE4her."},
        {"The game as it was meant to be played.", "Das Spiel, wie es gedacht war."},
        {"CREATE", "ERSTELLEN"},
        {"CANCEL", "ABBRECHEN"},
        {"The campaign maps were not found in the game files.", "Die Karten der Kampagne wurden in den Spieldateien nicht gefunden."},
        {"COMPLETED", "ABGESCHLOSSEN"},
        {"COMING SOON", "DEMN\xC4" "CHST"},
        {"CONQUEST %1  -  %2", "EROBERUNG %1  -  %2"},
        {"Completed - play it again any time.", "Abgeschlossen - jederzeit wieder spielbar."},
        {"Ready.", "Bereit."},
        {"Locked - complete the previous chapter first.", "Gesperrt - schlie\xDF" "en Sie zuerst das vorige Kapitel ab."},
        {"This chapter is not rebuilt for Reborn yet.", "Dieses Kapitel ist f\xFCr Reborn noch nicht nachgebaut."},
        {"PLAY AGAIN", "NOCHMAL SPIELEN"},
        {"PLAY", "SPIELEN"},
        {"Autosave", "Automatisch gespeichert"},
        {"Quick save", "Schnellspeicherung"},
        {"Saved game", "Spielstand"},
        {"Created", "Erstellt"},
        {"Could not write %1", "Konnte %1 nicht schreiben"},
        {"Autosaved", "Automatisch gespeichert"},
        {"Quick saved (F9 to load)", "Schnell gespeichert (F9 l\xE4" "dt)"},
        {"Game saved", "Spiel gespeichert"},
        {"Could not read the saved game.", "Der Spielstand konnte nicht gelesen werden."},
        {"This save is from a newer version of Gangland Reborn.", "Dieser Spielstand stammt aus einer neueren Version von Gangland Reborn."},
        {"The scenario of this save is missing.", "Das Szenario dieses Spielstands fehlt."},
        {"No quick save yet (F6 saves).", "Noch keine Schnellspeicherung (F6 speichert)."},
        {"Player", "Spieler"},
        {"Saved", "Gespeichert"},
        {"Play time", "Spielzeit"},
        {"Type", "Typ"},
        {"No saved games yet. Save during a mission from the pause menu (Esc), with F6, or let the missions autosave.", "Noch keine Spielst\xE4nde. Speichern Sie w\xE4hrend einer Mission im Pausemen\xFC (Esc), mit F6, oder lassen Sie die Missionen automatisch speichern."},
        {"LOAD", "LADEN"},
        {"Load this game? Progress since your last save is lost.", "Dieses Spiel laden? Der Fortschritt seit dem letzten Speichern geht verloren."},
        {"Delete \"%1\"?", "\"%1\" l\xF6schen?"},
        {"Saved game deleted", "Spielstand gel\xF6scht"},
        {"SAVE GAME", "SPIEL SPEICHERN"},
        {"Player: ", "Spieler: "},
        {"+  NEW SAVED GAME", "+  NEUER SPIELSTAND"},
        {"Saving here replaces this game.", "Speichern ersetzt diesen Spielstand."},
        {"Creates a new saved game with a picture of the current moment. F6 quick saves at any time, F9 loads the quick save.", "Erstellt einen neuen Spielstand mit einem Bild des aktuellen Moments. F6 speichert jederzeit schnell, F9 l\xE4" "dt die Schnellspeicherung."},
        {"SAVE", "SPEICHERN"},
        {"Replace \"%1\"?", "\"%1\" ersetzen?"},
        {"%1  -  change player", "%1  -  Spieler wechseln"},
        {"CONTINUE", "WEITER"},
        {"SINGLE PLAYER", "EINZELSPIELER"},
        {"SCENARIOS", "SZENARIEN"},
        {"FREE ROAM", "FREIES SPIEL"},
        {"SETTINGS", "EINSTELLUNGEN"},
        {"QUIT", "BEENDEN"},
        {"GANGLAND REBORN  -  new engine, original game data", "GANGLAND REBORN  -  neue Engine, originale Spieldaten"},
        {"%1 mod active", "%1 Mod aktiv"},
        {"%1 mods active", "%1 Mods aktiv"},
        // the main menu's top bar, stage and tabs (milestone X)
        {"FREE MODE", "FREIER MODUS"},
        {"MAP VIEWER", "KARTENANSICHT"},
        {"SANDBOX", "SANDBOX"},
        {"INSTALLED", "INSTALLIERT"},
        {"KEYS", "TASTEN"},
        {"CONTROLS", "STEUERUNG"},
        {"DEFAULTS", "STANDARD"},
        {"Quit Gangland Reborn?", "Gangland Reborn beenden?"},
        {"Profile name", "Profilname"},
        {"Progress", "Fortschritt"},
        {"Conquests", "Eroberungen"},
        {"Played", "Gespielt"},
        {"Saved games", "Gespeicherte Spiele"},
        {"Your boss", "Ihr Boss"},
        {"No saved game yet.", "Noch kein gespeichertes Spiel."},
        {"CHALLENGE %1  -  %2", "HERAUSFORDERUNG %1  -  %2"},
        {"Changes apply immediately. Saved in Reborn/settings.ini", "\xC4nderungen gelten sofort. Gespeichert in Reborn/settings.ini"},
        {"Click a key, then press the new one. Fixed: arrows scroll, 0 - 9 select a group (Ctrl + number: make one), F1 - F4 the "
         "function bar, F6 quick save, F9 quick load, Esc the menu",
         "Eine Taste anklicken, dann die neue dr\xFC" "cken. Fest: Pfeile scrollen, 0 - 9 w\xE4hlen eine Gruppe (Strg + Zahl: bilden), "
         "F1 - F4 die Funktionsleiste, F6 Schnellspeichern, F9 Schnellladen, Esc das Men\xFC"},
        // the PROFILE and FREE MODE tabs, SETTINGS' explanations (milestone X.B.3 - X.B.5)
        {"GENERAL", "ALLGEMEIN"},
        {"HALL OF FAME", "RUHMESHALLE"},
        {"Hall of Fame", "Ruhmeshalle"},
        {"Hall of Fame - all maps", "Ruhmeshalle - alle Karten"},
        {"Hall of Fame - this map", "Ruhmeshalle - diese Karte"},
        {"Unlocked super units", "Freigeschaltete Spezialeinheiten"},
        {"unlocked", "freigeschaltet"},
        {"locked", "gesperrt"},
        {"win challenge %1", "Herausforderung %1 gewinnen"},
        {"Delete profile", "Profil l\xF6schen"},
        {"1  Map", "1  Karte"},
        {"2  Families", "2  Familien"},
        {"3  Rules", "3  Regeln"},
        {"How strong this computer family plays, from weak to hard. NO CPU leaves its place empty.", "Wie stark diese Computer-Familie spielt, von schwach bis schwer - oder ihr Platz bleibt leer."},
        {"click for the four full tables", "Klick: die vier ganzen Tabellen"},
        {"click to show the three panels again", "Klick: wieder die drei Felder"},
        {"Load free mode game", "Spiel im freien Modus laden"},
        {"How the game uses the screen: in a window, full screen, or borderless over the whole desktop.", "Wie das Spiel den Bildschirm nutzt: im Fenster, im Vollbild oder rahmenlos \xFC" "ber den ganzen Desktop."},
        {"The size of the picture. Borderless always uses the desktop's size. A new one has to be confirmed within 15 seconds.", "Die Gr\xF6\xDF" "e des Bildes. Rahmenlos nutzt immer die Gr\xF6\xDF" "e des Desktops. Eine neue muss innerhalb von 15 Sekunden best\xE4tigt werden."},
        {"Waits for the screen's refresh, so the picture does not tear. Adaptive lets a late frame through at once.", "Wartet auf den Bildaufbau des Bildschirms, damit das Bild nicht rei\xDFt. Adaptiv l\xE4sst ein versp\xE4tetes Bild sofort durch."},
        {"The most frames per second the game draws; fewer save power and keep the card cooler.", "Die meisten Bilder pro Sekunde, die das Spiel zeichnet; weniger sparen Strom und halten die Grafikkarte k\xFChler."},
        {"Shows the frames per second on the screen.", "Zeigt die Bilder pro Sekunde auf dem Bildschirm."},
        {"Vulkan (the default) or OpenGL. Takes effect when the game starts the next time.", "Vulkan (Standard) oder OpenGL. Wirkt beim n\xE4" "chsten Start des Spiels."},
        {"Classic draws the city as the original did; Modern adds Reborn's light, shadows and effects (it needs a newer graphics card).", "Klassisch zeichnet die Stadt wie das Original; Modern f\xFCgt Reborns Licht, Schatten und Effekte hinzu (braucht eine neuere Grafikkarte)."},
        {"A film-like colour grade over the modern look.", "Eine film\xE4hnliche Farbgebung \xFC" "ber dem modernen Aussehen."},
        {"How the modern look smooths edges: over several frames, with a graphics card maker's upscaler, or by multisampling.", "Wie das moderne Aussehen Kanten gl\xE4ttet: \xFC" "ber mehrere Bilder, mit dem Upscaler eines Grafikkartenherstellers oder durch Multisampling."},
        {"Shadows and reflections traced on a card with ray tracing; Full traces the ambient light too. Costs speed.", "Schatten und Spiegelungen per Raytracing auf einer Karte, die es kann; Voll berechnet auch das Umgebungslicht. Kostet Tempo."},
        {"Fog and rain, fog and snow (Winter), or always clear weather.", "Nebel und Regen, Nebel und Schnee (Winter) oder immer klares Wetter."},
        {"The HD texture pack, once it was made with UpscaleTextures.bat.", "Das HD-Texturpaket, sobald es mit UpscaleTextures.bat erstellt wurde."},
        {"Rounder people: their models are smoothed when they load. Takes effect after a restart.", "Rundere Figuren: Ihre Modelle werden beim Laden gegl\xE4ttet. Wirkt nach einem Neustart."},
        {"The building under the mouse is cut open, so you see who is inside.", "Das Geb\xE4ude unter der Maus wird aufgeschnitten, damit Sie sehen, wer drinnen ist."},
        {"Draws the world smaller and scales it up: faster on slower cards at high resolutions. Auto chooses for you.", "Zeichnet die Welt kleiner und skaliert sie hoch: schneller auf langsameren Karten bei hohen Aufl\xF6sungen. Auto w\xE4hlt f\xFCr Sie."},
        {"Reborn's fairer rules, or exactly the original's.", "Reborns fairere Regeln oder genau die des Originals."},
        {"The damage of each hit rises over the man who took it.", "Der Schaden jedes Treffers steigt \xFC" "ber dem Getroffenen auf."},
        {"In a fight at a guarded business, your idle men nearby run to help.", "Bei einem Kampf an einem bewachten Gesch\xE4" "ft eilen Ihre unt\xE4tigen M\xE4nner in der N\xE4he zu Hilfe."},
        {"The size of the game's panels and buttons; Auto follows the screen's height.", "Die Gr\xF6\xDF" "e der Leisten und Kn\xF6pfe im Spiel; Auto folgt der H\xF6he des Bildschirms."},
        {"Draws the game's text from the system's fonts at the screen's resolution instead of the original's small bitmap fonts.", "Zeichnet die Texte des Spiels mit den Schriften des Systems in der Aufl\xF6sung des Bildschirms statt mit den kleinen Bitmap-Schriften des Originals."},
        {"The language of your Gangland copy, or the original English.", "Die Sprache Ihrer Gangland-Kopie oder das originale Englisch."},
        {"How loud the music plays.", "Wie laut die Musik spielt."},
        {"How loud the sounds and voices play.", "Wie laut Ger\xE4usche und Stimmen spielen."},
        {"Drive a car with a right click on where it should go, or with W A S D like the original (the click works too).", "Einen Wagen mit Rechtsklick auf das Ziel fahren oder mit W A S D wie im Original (der Klick geht auch)."},
        {"What a car you drive with the keys does to people in its way.", "Was ein mit den Tasten gefahrener Wagen mit Leuten im Weg macht."},
        {"Your men in your cars shoot out of the windows.", "Ihre M\xE4nner in Ihren Wagen schie\xDF" "en aus den Fenstern."},
        {"With men selected, W A S D scroll the view, or turn the men like in the original.", "Mit gew\xE4hlten M\xE4nnern scrollen W A S D die Ansicht oder drehen die M\xE4nner wie im Original."},
        {"How fast the view scrolls when the mouse touches the edge of the screen.", "Wie schnell die Ansicht scrollt, wenn die Maus den Bildschirmrand ber\xFChrt."},
        {"How fast the view moves while you hold Space and move the mouse.", "Wie schnell sich die Ansicht bewegt, wenn Sie die Leertaste halten und die Maus bewegen."},
        {"How fast the view turns while you hold Alt or drag with the right mouse button.", "Wie schnell sich die Ansicht dreht, wenn Sie Alt halten oder mit der rechten Maustaste ziehen."},
        {"Dragging moves the view the other way.", "Ziehen bewegt die Ansicht in die andere Richtung."},
        {"Turning goes the other way.", "Drehen geht in die andere Richtung."},
        // the MODS screen (milestone T.7)
        {"MODS", "MODS"},
        {"The mods in Reborn/mods, in their load order: the lower one wins when two change the same file.",
         "Die Mods in Reborn/mods in ihrer Ladereihenfolge: der untere gewinnt, wenn zwei dieselbe Datei \xE4ndern."},
        {"No mods found. A mod is a folder in Reborn/mods with a mod.ini - see docs/modding.md.",
         "Keine Mods gefunden. Ein Mod ist ein Ordner in Reborn/mods mit einer mod.ini - siehe docs/modding.md."},
        {"ERROR", "FEHLER"},
        {"by %1", "von %1"},
        {"version %1", "Version %1"},
        {"Its script stopped with an error:", "Sein Skript wurde mit einem Fehler beendet:"},
        {"Takes effect after a restart.", "Wirkt nach einem Neustart."},
        {"ENABLE", "AKTIVIEREN"},
        {"DISABLE", "DEAKTIVIEREN"},
        {"MOVE UP", "NACH OBEN"},
        {"MOVE DOWN", "NACH UNTEN"},
        {"requires the original Gangland installation", "ben\xF6tigt die originale Gangland-Installation"},
        {"Every map of the original game - fly around any district at any time of day.", "Jede Karte des Originalspiels - fliegen Sie zu jeder Tageszeit durch jedes Viertel."},
        {"Test scenarios for Gangland Reborn. Add your own in Reborn/scenarios or in a mod.", "Testszenarien f\xFCr Gangland Reborn. Eigene kommen nach Reborn/scenarios oder in einen Mod."},
        {"No scenarios found.", "Keine Szenarien gefunden."},
        {"Type: %1   -   from %2", "Typ: %1   -   aus %2"},
        {"START", "START"},
        {"Loading your saved game.", "Ihr Spielstand wird geladen."},
        {"RESUME", "FORTSETZEN"},
        {"RESTART", "NEU STARTEN"},
        {"Restart from the beginning? Progress since your last save is lost.", "Von vorn beginnen? Der Fortschritt seit dem letzten Speichern geht verloren."},
        {"MAIN MENU", "HAUPTMEN\xDC"},
        {"Leave to the main menu? Progress since your last save is lost.", "Zum Hauptmen\xFC? Der Fortschritt seit dem letzten Speichern geht verloren."},
        {"QUIT GAME", "SPIEL BEENDEN"},
        {"Quit Gangland Reborn? Progress since your last save is lost.", "Gangland Reborn beenden? Der Fortschritt seit dem letzten Speichern geht verloren."},
        {"F6 quick save  -  F9 quick load", "F6 schnell speichern  -  F9 schnell laden"},
        {"Reverting in %1 s.", "Zur\xFC" "ck in %1 s."},
        {"KEEP", "BEHALTEN"},
        {"YES", "JA"},
        {"REVERT", "ZUR\xDC" "CK"},
        {"NO", "NEIN"},
        {"On", "An"},
        {"Off", "Aus"},
        {"DISPLAY", "ANZEIGE"},
        {"Display mode", "Anzeigemodus"},
        {"Resolution", "Aufl\xF6sung"},
        {"Desktop", "Desktop"},
        {"VSync", "VSync"},
        {"Frame limit", "Bildraten-Grenze"},
        {"Show FPS", "FPS anzeigen"},
        {"GRAPHICS", "GRAFIK"},
        {"Look", "Darstellung"},
        {"Weather", "Wetter"},
        {"Render scale", "Aufl\xF6sung 3D"},
        {"Auto", "Automatisch"},
        {"Original", "Original"},
        {"Balance", "Spielbalance"},
        {"GAMEPLAY", "SPIEL"},
        {"Damage numbers", "Schadenszahlen"},
        {"Reinforcements", "Verst\xE4rkung"},
        {"Reborn", "Reborn"},
        {"Open building under cursor", "Geb\xE4ude unter Maus \xF6" "ffnen"},
        {"HUD size", "HUD-Gr\xF6\xDF" "e"},
        {"Sharp text", "Scharfe Schrift"},
        {"HD textures", "HD-Texturen"},
        {"Smooth characters (after restart)", "Runde Figuren (nach Neustart)"},
        {"Modern", "Modern"},
        {"Classic", "Klassisch"},
        {"Film look", "Filmlook"},
        {"Smooth edges", "Kantengl\xE4ttung"},
        {"Ray tracing", "Raytracing"},
        {"Full", "Voll"},
        {"Vulkan", "Vulkan"},
        {"OpenGL", "OpenGL"},
        {"Renderer (after restart)", "Renderer (nach Neustart)"},
        {" (not available: OpenGL)", " (nicht verf\xFCgbar: OpenGL)"},
        {"Temporal", "Temporal"},
        {"Multisample", "Multisampling"},
        {"Not made yet", "Noch nicht erstellt"},
        {" (native)", " (nativ)"},
        {"Language", "Sprache"},
        {"AUDIO", "AUDIO"},
        {"INTERFACE", "OBERFL\xC4" "CHE"},
        {"Music volume", "Musiklautst\xE4rke"},
        {"Effects volume", "Effektlautst\xE4rke"},
        {"Saved in Reborn/settings.ini", "Gespeichert in Reborn/settings.ini"},
        {"Keep these display settings?", "Diese Anzeige-Einstellungen behalten?"},
        {"RESET", "ZUR\xDC" "CKSETZEN"},
        {"Reset all settings to their defaults?", "Alle Einstellungen auf die Standardwerte zur\xFC" "cksetzen?"},
        {" (not supported: On)", " (nicht unterst\xFCtzt: An)"},
        {"Borderless", "Randlos"},
        {"Fullscreen", "Vollbild"},
        {"Windowed", "Fenster"},
        {"Adaptive", "Adaptiv"},
        {"Unlimited", "Unbegrenzt"},
        {"LOADING...", "LADEN..."},
        {"SELECTED PROFILE", "GEW\xC4HLTES PROFIL"},
        {"Produces", "Produziert"},
        {"%1 %2 every 3 s", "%1 %2 alle 3 s"},
        {"Workers", "Arbeiter"},
        {"%1 of %2", "%1 von %2"},
        {"Liquor", "Alkohol"},
        {"ON", "AN"},
        {"OFF", "AUS"},
        {"food", "Lebensmittel"},
        {"liquor", "Alkohol"},
        {"jewellery", "Schmuck"},
        {"stolen goods", "Diebesgut"},
        {"spare parts", "Ersatzteile"},
        {"antiques", "Antiquit\xE4ten"},
        {"information", "Informationen"},
        {"clothes", "Kleidung"},
        // milestone 9D.9 / 9D.10: time bombs, businessmen and lawyers
        {"Not enough explosives - a bomb takes %1", "Nicht genug Sprengstoff - eine Bombe braucht %1"},
        {"The bomb is ticking - 10 seconds!", "Die Bombe tickt - 10 Sekunden!"},
        {"The bomb is defused", "Die Bombe ist entsch\xE4rft"},
        {"Your %1 was blown up!", "Euer %1 wurde in die Luft gesprengt!"},
        {"%1 is destroyed", "%1 ist zerst\xF6rt"},
        {"The civilian works for us now - you see what he sees", "Der Zivilist arbeitet jetzt f\xFCr uns - ihr seht, was er sieht"},
        {"To the office", "Ab ins B\xFCro"},
        {"Income boost", "Einnahmen-Bonus"},
        {"State", "Zustand"},
        {"blown up", "gesprengt"},
        {"Level %1", "Stufe %1"},
        {"Recruits", "Rekruten"},
        {"Winter", "Winter"},
        {"To the church!", "Zur Kirche!"},
        // milestone U: the SANDBOX tab, its rules and goals
        {"Preset", "Vorgabe"},
        {"Starting style", "Startart"},
        {"Arrival", "Ankunft"},
        {"Be the boss", "Selbst der Boss"},
        {"Take him down", "Schaltet ihn aus"},
        {"Default", "Standard"},
        {"See everything", "Alles sehen"},
        {"Take down %1", "Schaltet %1 aus"},
        {"Defend", "Verteidigen"},
        {"Scout", "Erkunden"},
        {"Talk to %1", "Redet mit %1"},
        {"Good to see you, my friend.", "Sch\xF6n, euch zu sehen, mein Freund."},
        {"Good to see you, my friend. %1", "Sch\xF6n, euch zu sehen, mein Freund. %1"},
        {"Attack", "Angriff"},
        {"Takeover", "\xDC" "bernahme"},
        {"Extort", "Erpressung"},
        {"Recruit", "Anheuern"},
        {"Arrival: a capo with jobs from the boss - force an attack on him to take his place. Boss: your own safehouse and two guards. Take him down: enough men to kill the boss at once.", "Ankunft: ein Capo mit Auftr\xE4gen vom Boss - erzwingt einen Angriff auf ihn, um seinen Platz einzunehmen. Boss: eigener Unterschlupf und zwei Leibw\xE4" "chter. Schaltet ihn aus: genug M\xE4nner, um den Boss sofort zu t\xF6ten."},
        {"Your own", "Eigene Regeln"},
        {"You win when every goal that is set is reached. The game goes on after that.", "Ihr gewinnt, wenn jedes gesetzte Ziel erreicht ist. Danach geht das Spiel weiter."},
        {"No goal is set: nobody wins, the game goes on as long as you like.", "Kein Ziel gesetzt: Niemand gewinnt, das Spiel l\xE4" "uft, solange ihr wollt."},
        {"More rules in the SANDBOX: start money, police, weather, goals - and the whole city.", "Mehr Regeln in der SANDBOX: Startgeld, Polizei, Wetter, Ziele - und die ganze Stadt."},
        {"Hall of Fame - this map's sandbox games", "Ruhmeshalle - Sandbox-Spiele dieser Karte"},
        {"Your start", "Euer Start"},
        {"The city", "Die Stadt"},
        {"Rivals and economy", "Rivalen und Wirtschaft"},
        {"Goals", "Ziele"},
        {"Money", "Geld"},
        {"The money your family starts with.", "Das Geld, mit dem eure Familie beginnt."},
        {"Men", "M\xE4" "nner"},
        {"Men who stand with your boss when the game starts.", "M\xE4" "nner, die zu Spielbeginn bei eurem Boss stehen."},
        {"Their type", "Ihre Art"},
        {"What kind of men they are.", "Was f\xFC" "r M\xE4" "nner das sind."},
        {"Your ammunition at the start, compared with the map's.", "Eure Munition zu Beginn, verglichen mit der Vorgabe der Karte."},
        {"Medikits", "Medikits"},
        {"Your medikits at the start, compared with the map's.", "Eure Medikits zu Beginn, verglichen mit der Vorgabe der Karte."},
        {"Businesses", "Gesch\xE4" "fte"},
        {"Businesses next to your safehouse that are yours from the start.", "Gesch\xE4" "fte neben eurem Unterschlupf, die euch von Anfang an geh\xF6" "ren."},
        {"Car", "Auto"},
        {"A car waiting at your safehouse.", "Ein Auto, das an eurem Unterschlupf wartet."},
        {"Off: no street cops. Strong: two patrols at every police station.", "Aus: keine Streifenpolizisten. Stark: zwei Streifen an jeder Polizeiwache."},
        {"Strong", "Stark"},
        {"Chief of Police", "Polizeichef"},
        {"The Chief of Police and his visits to the families' safehouses.", "Der Polizeichef und seine Besuche bei den Unterschlupfen der Familien."},
        {"People", "Leute"},
        {"How many people are in the streets, compared with the map's.", "Wie viele Leute auf den Stra\xDF" "en sind, verglichen mit der Vorgabe der Karte."},
        {"Start hour", "Startstunde"},
        {"The hour of the day the game starts at.", "Die Tageszeit, zu der das Spiel beginnt."},
        {"As the map", "Wie die Karte"},
        {"Clock", "Uhr"},
        {"How fast the day passes. At 100 % a game hour takes 30 seconds, as in the original.", "Wie schnell der Tag vergeht. Bei 100 % dauert eine Spielstunde 30 Sekunden, wie im Original."},
        {"Stopped", "Angehalten"},
        {"As in SETTINGS, always the same, or changing with the day whatever SETTINGS say.", "Wie in den EINSTELLUNGEN, immer gleich, oder wechselnd im Lauf des Tages, egal was die EINSTELLUNGEN sagen."},
        {"As in settings", "Wie eingestellt"},
        {"Clear", "Klar"},
        {"Rain", "Regen"},
        {"Snow", "Schnee"},
        {"Fog", "Nebel"},
        {"Changing", "Wechselnd"},
        {"Fog of war", "Nebel des Krieges"},
        {"Off: you see the whole city. See everything: also every man of the rivals, and what they are up to, on the maps.", "Aus: Ihr seht die ganze Stadt. Alles sehen: auf den Karten auch jeden Mann der Rivalen und was sie vorhaben."},
        {"Rival money", "Geld der Rivalen"},
        {"The money every computer family starts with.", "Das Geld, mit dem jede Computer-Familie beginnt."},
        {"Rival men", "M\xE4" "nner der Rivalen"},
        {"How many men a computer family may hire, compared with the map's limit.", "Wie viele M\xE4" "nner eine Computer-Familie anheuern darf, verglichen mit der Grenze der Karte."},
        {"Rivals allied", "Rivalen verb\xFC" "ndet"},
        {"The computer families do not fight each other - only you.", "Die Computer-Familien bek\xE4" "mpfen einander nicht - nur euch."},
        {"Income", "Einnahmen"},
        {"What every business earns, for all families.", "Was jedes Gesch\xE4" "ft einbringt, f\xFC" "r alle Familien."},
        {"Price of men", "Preis der M\xE4" "nner"},
        {"What hiring a man costs.", "Was es kostet, einen Mann anzuheuern."},
        {"Price of weapons", "Preis der Waffen"},
        {"What the arms dealers ask.", "Was die Waffenh\xE4" "ndler verlangen."},
        {"Wipe out the rivals", "Rivalen ausl\xF6" "schen"},
        {"Goal: no other family is left.", "Ziel: Keine andere Familie ist mehr \xFC" "brig."},
        {"Own businesses", "Gesch\xE4" "fte besitzen"},
        {"Goal: this many businesses are yours.", "Ziel: So viele Gesch\xE4" "fte geh\xF6" "ren euch."},
        {"Own a district", "Ein Viertel besitzen"},
        {"Goal: every business of one district is yours.", "Ziel: Jedes Gesch\xE4" "ft eines Viertels geh\xF6" "rt euch."},
        {"Own the city", "Die Stadt besitzen"},
        {"Goal: every business of the map is yours.", "Ziel: Jedes Gesch\xE4" "ft der Karte geh\xF6" "rt euch."},
        {"Reach money", "Geld erreichen"},
        {"Goal: your family has this much money.", "Ziel: Eure Familie hat so viel Geld."},
        {"Survive days", "Tage \xFC" "berleben"},
        {"Goal: your boss is alive after this many game days (a day takes 12 minutes at 100 %).", "Ziel: Euer Boss lebt nach so vielen Spieltagen noch (ein Tag dauert 12 Minuten bei 100 %)."},
        {"Time limit", "Zeitgrenze"},
        {"Minutes of play to reach the goals in; after that the game is lost.", "Spielminuten, um die Ziele zu erreichen; danach ist das Spiel verloren."},
        {"Standard", "Standard"},
        {"The Skirmish's rules: the map's start, and the last family standing wins.", "Die Regeln des Gepl\xE4" "nkels: der Start der Karte, und die letzte Familie gewinnt."},
        {"Rich start", "Reicher Start"},
        {"Money, four gunmen, three businesses and a car from the first minute.", "Geld, vier Sch\xFC" "tzen, drei Gesch\xE4" "fte und ein Auto von der ersten Minute an."},
        {"Hard times", "Harte Zeiten"},
        {"Little money, strong police, and rich rivals who stand together against you.", "Wenig Geld, starke Polizei und reiche Rivalen, die gemeinsam gegen euch stehen."},
        {"Businessman", "Gesch\xE4" "ftsmann"},
        {"No police and weak rivals: the goal is to own every business of the map.", "Keine Polizei und schwache Rivalen: Das Ziel ist, jedes Gesch\xE4" "ft der Karte zu besitzen."},
        {"No goal and nobody wins: play as long as you like, with the whole city in view.", "Kein Ziel und niemand gewinnt: Spielt, solange ihr wollt, mit der ganzen Stadt im Blick."},
        {"%1 left", "noch %1"},
        {"Day %1 of %2", "Tag %1 von %2"},
        {"Time left", "Restzeit"},
        {"You have reached your goals!", "Ihr habt eure Ziele erreicht!"},
        {"The time is up!", "Die Zeit ist um!"},
        {"The City", "Die Stadt"},
        {"All four districts", "Alle vier Viertel"},
        {"THE CITY", "DIE STADT"},
        {"Little Italy, the Docks, the Suburbs and the Strip in one map: the whole city, with avenues between its districts.", "Little Italy, die Docks, die Vororte und der Strip in einer Karte: die ganze Stadt, mit Alleen zwischen ihren Vierteln."},
        // milestone 10.2: the SKIRMISH screen
        {"%1  -  %2 families", "%1  -  %2 Familien"},
        {"Computer families", "Computer-Familien"},
        {"Choose at least one computer family.", "W\xE4hlt mindestens eine Computer-Familie."},
        {"Victory", "Sieg"},
        {"Challenges", "Herausforderungen"},
        {"Defeat all bosses", "Alle Bosse besiegen"},
        {"Endless", "Endlos"},
        {"No winner", "Kein Sieger"},
        {"The last family standing wins.", "Die letzte Familie, die \xFC" "brig bleibt, gewinnt."},
        {"Beaten families are out, but the game never ends - play on after the last rival is gone.",
         "Besiegte Familien scheiden aus, aber das Spiel endet nie - spielt weiter, wenn der letzte Rivale weg ist."},
        {"Nobody wins or loses: families stay in the game even when their capo dies.",
         "Niemand gewinnt oder verliert: Die Familien bleiben im Spiel, auch wenn ihr Capo stirbt."},
        {"The multiplayer maps were not found in the game files.", "Die Mehrspieler-Karten wurden in den Spieldateien nicht gefunden."},
        {"Weak Computer", "Schwacher Computer"},
        {"Local Computer", "Lokaler Computer"},
        // milestone 10.5: the Hall of Fame's lines the game's German locale leaves out
        {"Fastest Death", "Schnellster Tod"},
        {"Resigned Games", "Aufgegebene Spiele"},
        {"Resources Lost", "Verlorene Ressourcen"},
        {"Favor Gunman", "Beliebtester Bewaffneter"},
        {"The police closed your racket in the %1", "Die Polizei hat eure Schutzgelderpressung im %1 beendet"},
        // T.3 / T.4: the roster, the empire, the game speed
        {"Your men / your businesses", "Ihre M\xE4nner / Ihre Gesch\xE4" "fte"},
        {"Next man without an order", "N\xE4" "chster Mann ohne Befehl"},
        {"Game faster", "Spiel schneller"},
        {"Game slower", "Spiel langsamer"},
        {"EMPIRE", "IMPERIUM"},
        {"Game speed %1x", "Spieltempo %1x"},
        {"Every man has an order", "Jeder Mann hat einen Befehl"},
        {"In a car", "Im Wagen"},
        {"Getting into a car", "Steigt in einen Wagen"},
        {"Busy", "Besch\xE4" "ftigt"},
        {"Guards %1", "Bewacht %1"},
        {"Guard post", "Wachposten"},
        {"Patrol (%1 stops)", "Patrouille (%1 Punkte)"},
        {"Patrol", "Patrouille"},
        {"In the office", "Im B\xFCro"},
        {"Bribing", "Besticht"},
        {"Bomb job", "Bombenauftrag"},
        {"Fetching a crate", "Holt eine Kiste"},
        {"Healing", "Heilt sich"},
        {"Fighting", "K\xE4mpft"},
        {"Running", "Rennt"},
        {"Walking", "Geht"},
        {"Idle", "Ohne Befehl"},
        {"Near %1", "Bei %1"},
        {"Street", "Stra\xDF" "e"},
        {"YOUR MEN (%1)", "IHRE M\xC4NNER (%1)"},
        {"YOUR EMPIRE (%1)", "IHR IMPERIUM (%1)"},
        {"Paused", "Pause"},
        {"Speed %1x", "Tempo %1x"},
        {"Only idle men (%1)", "Nur M\xE4nner ohne Befehl (%1)"},
        {"Click: select (Shift: add)  -  double click: go there  -  wheel: scroll  -  %1: your businesses  -  Esc: close",
         "Klick: ausw\xE4hlen (Umschalt: hinzuf\xFCgen)  -  Doppelklick: dorthin  -  Rad: bl\xE4ttern  -  %1: Ihre Gesch\xE4"
         "fte  -  Esc: schlie\xDF" "en"},
        {"Double click: go there  -  click a title: sort  -  wheel: scroll  -  %1 / Esc: close",
         "Doppelklick: dorthin  -  Klick auf einen Titel: sortieren  -  Rad: bl\xE4ttern  -  %1 / Esc: schlie\xDF" "en"},
        {"Nobody here", "Niemand da"},
        {"Level", "Stufe"},
        {"Weapon", "Waffe"},
        {"Bullets", "Munition"},
        {"Where", "Wo"},
        {"Order", "Befehl"},
        {"Holding", "Besitz"},
        {"Income a day", "Einnahmen am Tag"},
        {"Guards", "Wachen"},
        {"Last attack", "Letzter Angriff"},
        {"Unarmed", "Unbewaffnet"},
        {"%1 men  -  %2 idle  -  %3 badly wounded  -  key %4: the next idle man",
         "%1 M\xE4nner  -  %2 ohne Befehl  -  %3 schwer verletzt  -  Taste %4: der n\xE4" "chste ohne Befehl"},
        {"Owned, extorted by %1", "Eigenes, erpresst von %1"},
        {"Owned", "Eigenes"},
        {"Extorted (%1%)", "Erpresst (%1%)"},
        {"Now", "Jetzt"},
        {"%1 min ago", "vor %1 Min."},
        {"Police raid", "Razzia"},
        {"The chief waits", "Der Polizeichef wartet"},
        {"The chief is coming", "Der Polizeichef kommt"},
        {"%1 (%2 dead)", "%1 (%2 tot)"},
        {"Total: %1 businesses  -  %2 customers  -  income %3 a day  -  %4 guards",
         "Gesamt: %1 Gesch\xE4" "fte  -  %2 Kunden  -  Einnahmen %3 am Tag  -  %4 Wachen"},
        {"Money: %1  -  wanted by the police: %2 of 999  -  a day: the last 12 minutes",
         "Geld: %1  -  von der Polizei gesucht: %2 von 999  -  ein Tag: die letzten 12 Minuten"},
    };
    return texts;
}

/// Latin-1 upper case (the game's text files are Latin-1): a..z, à..þ (not ß, not ÷).
std::string UpperLatin1(std::string s) {
    for (char& c : s) {
        const unsigned char u = (unsigned char)c;
        if (u >= 'a' && u <= 'z') c = (char)(u - 32);
        else if (u >= 0xE0 && u <= 0xFE && u != 0xF7) c = (char)(u - 32);
    }
    return s;
}

/// Latin-1 lower case.
std::string LowerLatin1(std::string s) {
    for (char& c : s) {
        const unsigned char u = (unsigned char)c;
        if (u >= 'A' && u <= 'Z') c = (char)(u + 32);
        else if (u >= 0xC0 && u <= 0xDE && u != 0xD7) c = (char)(u + 32);
    }
    return s;
}

/// "SAVE GAME" yes, "Save game" no.
bool AllCaps(const std::string& s) {
    bool letter = false;
    for (unsigned char c : s) {
        if (std::islower(c)) return false;
        letter = letter || std::isupper(c);
    }
    return letter;
}

/// German if many translations carry umlauts or common German words.
bool LooksGerman(const std::unordered_map<std::string, std::string>& reverse) {
    size_t german = 0, total = 0;
    for (const auto& entry : reverse) {
        const std::string& t = entry.first;
        ++total;
        if (t.find_first_of("\xE4\xF6\xFC\xDF\xC4\xD6\xDC") != std::string::npos || t.find(" der ") != std::string::npos ||
            t.find(" und ") != std::string::npos || t.find(" nicht ") != std::string::npos)
            ++german;
    }
    return total > 0 && german * 10 > total;
}

}  // namespace

Localization& GetLocalization() {
    static Localization instance;
    return instance;
}

std::string Tr(const std::string& english) { return GetLocalization().Get(english); }

std::string TrF(const std::string& english, std::initializer_list<std::string> values) {
    std::string text = Tr(english);
    int n = 0;
    for (const std::string& value : values) {
        const std::string mark = "%" + std::to_string(++n);
        for (size_t at = text.find(mark); at != std::string::npos; at = text.find(mark, at + value.size()))
            text.replace(at, mark.size(), value);
    }
    return text;
}

std::string Localization::CopyLocale() {
    IniFile ini;
    if (!ini.Load("data/locale/settings.ini")) return "";
    return Trim(ini.Get("startup", "locale"));
}

bool Localization::LoadLcl(const std::string& name, Lcl& out) {
    out = Lcl{};
    std::string text;
    if (name.empty() || !GetVfs().ReadText("data/locale/" + name + ".lcl", text)) return false;
    std::vector<std::string> block;
    auto flush = [&] {
        if (block.size() >= 2) {
            ++out.entries;
            const std::string& category = block[0];
            const std::string& english = block[1];
            const std::string translation = block.size() >= 3 ? block[2] : "";
            if (ToLower(category) == "filename") {
                if (!translation.empty()) out.redirects.push_back({english, translation});
            } else if (!translation.empty()) {
                out.byKey.emplace(ToLower(category) + "\n" + english, translation);
                out.byEnglish.emplace(english, translation);
                out.byLower.emplace(LowerLatin1(english), translation);
                out.reverse.emplace(translation, english);
            }
        }
        block.clear();
    };
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        if (line.empty()) flush();
        else block.push_back(line);
        start = end + 1;
    }
    flush();
    return true;
}

const std::string& Localization::CopyLanguage() {
    if (!mCopyChecked) {
        mCopyChecked = true;
        Lcl lcl;
        const std::string locale = CopyLocale();
        if (LoadLcl(locale, lcl) && !lcl.reverse.empty()) {
            mCopyHasTranslation = true;
            mCopyLanguage = LooksGerman(lcl.reverse) ? "Deutsch" : locale;
        }
    }
    return mCopyLanguage;
}

bool Localization::HasTranslation() {
    CopyLanguage();
    return mCopyHasTranslation;
}

void Localization::AddRebornTexts(const std::string& language) {
    if (language != "Deutsch") return;
    for (const auto& [english, german] : RebornGerman()) {
        // the copy's text wins, unless it is the same words in capitals: then Reborn's spelling keeps the nouns'
        // capitals when the casing is fitted ("LEICHTE KAMPAGNE" -> "Leichte Kampagne", not "Leichte kampagne")
        const auto sameInCaps = [&](const std::string& copy) { return AllCaps(copy) && copy == UpperLatin1(german); };
        if (auto it = mLcl.byEnglish.find(english); it != mLcl.byEnglish.end() && sameInCaps(it->second)) it->second = german;
        else mLcl.byEnglish.emplace(english, german);
        if (auto it = mLcl.byLower.find(LowerLatin1(english)); it != mLcl.byLower.end() && sameInCaps(it->second)) it->second = german;
        else mLcl.byLower.emplace(LowerLatin1(english), german);
        mLcl.reverse.emplace(german, english);
    }
    for (const auto& [english, german] : mExtraGerman) {
        mLcl.byEnglish[english] = german;
        mLcl.byLower[LowerLatin1(english)] = german;
        mLcl.reverse.emplace(german, english);
    }
}

void Localization::AddGerman(const std::string& english, const std::string& german) {
    if (english.empty() || german.empty()) return;
    mExtraGerman.emplace_back(english, german);
    if (mTranslated && CopyLanguage() == "Deutsch") {
        mLcl.byEnglish[english] = german;
        mLcl.byLower[LowerLatin1(english)] = german;
        mLcl.reverse.emplace(german, english);
    }
}

void Localization::Select(const std::string& setting) {
    mSetting = ToLower(Trim(setting)) == "english" ? "english" : "auto";
    mLcl = Lcl{};
    mTranslated = false;
    if (mSetting == "auto") {
        const std::string locale = CopyLocale();
        if (LoadLcl(locale, mLcl)) {
            mTranslated = !mLcl.reverse.empty();
            AddRebornTexts(CopyLanguage());
        }
    }
    mEntryCount = mLcl.entries;
    mRedirectCount = mLcl.redirects.size();
    // the copy's pictures and voices: only with its language (English = the original files)
    GetVfs().SetRedirects(mTranslated ? mLcl.redirects : std::vector<std::pair<std::string, std::string>>{});
    LogInfo("language: %s (%zu texts, %zu file moves)", Current().c_str(), mLcl.byEnglish.size(),
            mTranslated ? mLcl.redirects.size() : (size_t)0);
}

std::string Localization::Get(const std::string& category, const std::string& english) const {
    if (!mTranslated || english.empty()) return english;
    if (!category.empty()) {
        auto it = mLcl.byKey.find(ToLower(category) + "\n" + english);
        if (it != mLcl.byKey.end()) return it->second;
    }
    auto it = mLcl.byEnglish.find(english);
    if (it == mLcl.byEnglish.end()) {
        it = mLcl.byLower.find(LowerLatin1(english));   // the menus spell some labels differently
        if (it == mLcl.byLower.end()) {
            if (mReportMissing && !mLcl.reverse.count(english) &&
                std::any_of(english.begin(), english.end(), [](unsigned char c) { return std::isalpha(c); }) &&
                mMissing.emplace(english, true).second)
                LogInfo("untranslated: \"%s\"", english.c_str());
            return english;
        }
    }
    // keep the casing of the English label: "SAVE" -> "SPEICHERN", "Shadows" -> "Schatten" (not "SCHATTEN")
    if (AllCaps(english)) return UpperLatin1(it->second);
    if (AllCaps(it->second)) {
        std::string t = LowerLatin1(it->second);
        t[0] = UpperLatin1(t.substr(0, 1))[0];
        return t;
    }
    return it->second;
}

std::string Localization::English(const std::string& text) const {
    auto it = mLcl.reverse.find(text);
    return it != mLcl.reverse.end() ? it->second : text;
}

}  // namespace reborn

// Checks which web links are taken for disc or tape images. The addresses are real ones.
#include "../core/files.h"
#include <cstdio>
int main() {
    const std::string s = "https://www.stairwaytohell.com/";
    const std::string pages[] = {
        s, s + "bbc/index.html", s + "bbc/homepage.html", s + "bbc/diskimages.html", s + "bbc/tapeimages.html", s + "bbc/archive/",
        s + "bbc/archive/diskimages/reclist.php?sort=name&filter=.zip", s + "bbc/archive/diskimages/reclist.php?sort=dir&filter=.zip",
        s + "bbc/archive/diskimages/reclist.php?sort=date&filter=.zip", s + "bbc/archive/diskimages/reclist.php?sort=size&filter=.zip",
        s + "bbc/archive/tapeimages/reclist.php?sort=name&filter=.zip", s + "bbc/archive/tapeimages/reclist.php?sort=dir&filter=.zip",
        s + "bbc/archive/tapeimages/reclist.php?sort=name&filter=%2Ezip", s + "bbc/archive/tapeimages/reclist.php?filter=*.uef",
        s + "bbc/archive/diskimages/AnF", s + "bbc/tapelog.txt", s + "electron/indexer.html", s + "bbc/tapeimages.html#running"};
    const std::string images[] = {
        s + "bbc/archive/diskimages/Database/10OfTheBestGames.zip", s + "bbc/archive/diskimages/MRM/3DMunchy-MRM-alt.zip",
        s + "bbc/archive/tapeimages/SoftwareInvasion/3DGrandPrix_B.hq.zip", s + "bbc/archive/tapeimages/Players/3DSnooker_RUN_B.zip",
        s + "play.html?autoboot&disc=" + s + "a/Game.ssd", s + "play.html?tape=/a/Game.uef"};
    int bad = 0;
    for (auto &u : pages) if (!imageInLink(u, true).empty()) { printf("page taken for an image: %s\n", u.c_str()); bad++; }
    for (auto &u : images) if (imageInLink(u, true).empty()) { printf("image missed: %s\n", u.c_str()); bad++; }
    puts(bad ? "FAIL" : "PASS");
    return bad != 0;
}

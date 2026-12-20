#include "portmaster.h"

#include <stdlib.h>
#include <string.h>
#if !defined(_WIN32) && !defined(__wasi__)
#include <sys/stat.h>
#endif

static const char SCRIPT[] =
    "#!/bin/bash\n"
    "\n"
    "XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}\n"
    "\n"
    "if [ -d \"/opt/system/Tools/PortMaster/\" ]; then\n"
    "  controlfolder=\"/opt/system/Tools/PortMaster\"\n"
    "elif [ -d \"/opt/tools/PortMaster/\" ]; then\n"
    "  controlfolder=\"/opt/tools/PortMaster\"\n"
    "elif [ -d \"$XDG_DATA_HOME/PortMaster/\" ]; then\n"
    "  controlfolder=\"$XDG_DATA_HOME/PortMaster\"\n"
    "else\n"
    "  controlfolder=\"/roms/ports/PortMaster\"\n"
    "fi\n"
    "\n"
    "source \"$controlfolder/control.txt\"\n"
    "[ -f \"$controlfolder/mod_${CFW_NAME}.txt\" ] && source \"$controlfolder/mod_${CFW_NAME}.txt\"\n"
    "get_controls\n"
    "\n"
    "GAMEDIR=\"/$directory/ports/omori\"\n"
    "GAME=\"omori.aarch64\"\n"
    "\n"
    "cd \"$GAMEDIR\" || exit 1\n"
    "> \"$GAMEDIR/log.txt\" && exec > >(tee \"$GAMEDIR/log.txt\") 2>&1\n"
    "\n"
    "[ \"${#sdl_controllerconfig}\" -lt 100000 ] && export SDL_GAMECONTROLLERCONFIG=\"$sdl_controllerconfig\"\n"
    "\n"
    "$ESUDO chmod +x \"$GAMEDIR/$GAME\"\n"
    "${GPTOKEYB2:-$GPTOKEYB} \"$GAME\" &\n"
    "command -v pm_platform_helper > /dev/null && pm_platform_helper \"$GAMEDIR/$GAME\"\n"
    "\"./$GAME\"\n"
    "\n"
    "if command -v pm_finish > /dev/null; then\n"
    "  pm_finish\n"
    "else\n"
    "  $ESUDO kill -9 $(pidof gptokeyb)\n"
    "  $ESUDO systemctl restart oga_events 2> /dev/null &\n"
    "  printf \"\\033c\" > /dev/tty1\n"
    "fi\n";

static const char PORT_JSON[] =
    "{\n"
    "  \"version\": 4,\n"
    "  \"name\": \"omori.zip\",\n"
    "  \"items\": [\n"
    "    \"OMORI.sh\",\n"
    "    \"omori\"\n"
    "  ],\n"
    "  \"items_opt\": [],\n"
    "  \"attr\": {\n"
    "    \"title\": \"OMORI\",\n"
    "    \"porter\": [\n"
    "      \"kotwicha\"\n"
    "    ],\n"
    "    \"desc\": \"Explore a strange world full of colorful friends and foes. When the time comes, the path you've chosen will determine your fate... and "
    "perhaps the fate of others as well.\",\n"
    "    \"inst\": \"Built from your own copy of the game, ready to run.\",\n"
    "    \"genres\": [\n"
    "      \"rpg\"\n"
    "    ],\n"
    "    \"image\": {\n"
    "      \"covers\": [\n"
    "        \"cover.png\"\n"
    "      ]\n"
    "    },\n"
    "    \"rtr\": true,\n"
    "    \"exp\": false,\n"
    "    \"runtime\": [],\n"
    "    \"store\": [\n"
    "      {\n"
    "        \"name\": \"Steam\",\n"
    "        \"gameurl\": \"https://store.steampowered.com/app/1150690/OMORI/\",\n"
    "        \"developerurl\": \"https://www.omori-game.com/\"\n"
    "      }\n"
    "    ],\n"
    "    \"availability\": \"paid\",\n"
    "    \"reqs\": [],\n"
    "    \"arch\": [\n"
    "      \"aarch64\"\n"
    "    ],\n"
    "    \"min_glibc\": \"2.17\"\n"
    "  }\n"
    "}\n";

static const char GAMEINFO[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                               "<gameList>\n"
                               "  <game>\n"
                               "    <path>./OMORI.sh</path>\n"
                               "    <name>OMORI</name>\n"
                               "    <desc>Explore a strange world full of colorful friends and foes. When the time comes, the path you've chosen will "
                               "determine your fate... and perhaps the fate of others as well.</desc>\n"
                               "    <releasedate>20201225T000000</releasedate>\n"
                               "    <developer>OMOCAT, LLC</developer>\n"
                               "    <publisher>OMOCAT, LLC</publisher>\n"
                               "    <genre>Role playing games</genre>\n"
                               "    <image>./omori/cover.png</image>\n"
                               "  </game>\n"
                               "</gameList>\n";

int portmaster_elf_check(const uint8_t* d, size_t len) {
    return len >= 64 && !memcmp(d, "\x7f" "ELF", 4) && d[4] == 2 && d[5] == 1 && d[18] == 183 && d[19] == 0;
}

int portmaster_write_program(const char* path, const void* data, size_t len) {
    if (!file_write(path, data, len)) return 0;
#if !defined(_WIN32) && !defined(__wasi__)
    chmod(path, 0755);
#endif
    return 1;
}

int portmaster_write(const char* out, const Buf* engine, const Buf* cover) {
    char* dir = path_join(out, "omori");
    char* script = path_join(out, PORTMASTER_SCRIPT);
    char* program = path_join(dir, "omori.aarch64");
    char* port = path_join(dir, "port.json");
    char* info = path_join(dir, "gameinfo.xml");
    char* art = path_join(dir, "cover.png");
    int ok = portmaster_write_program(script, SCRIPT, sizeof(SCRIPT) - 1) && portmaster_write_program(program, engine->data, engine->len) &&
             file_write(port, PORT_JSON, sizeof(PORT_JSON) - 1) && file_write(info, GAMEINFO, sizeof(GAMEINFO) - 1) && file_write(art, cover->data, cover->len);
    free(dir);
    free(script);
    free(program);
    free(port);
    free(info);
    free(art);
    return ok;
}

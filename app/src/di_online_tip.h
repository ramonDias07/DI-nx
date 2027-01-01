// di-nx (2026-12-31, from lp2-nx t103): the online notice at the main menu, in game_menu_text.h's twelve rows (English,
// French, German, Italian, Spanish, Polish, Russian, Portuguese, Japanese, Korean, Chinese Simplified, Chinese
// Traditional). This port leaves Chinese out: the two Chinese rows carry the English text. The menu's own names stay as
// the menu shows them (English). UTF-8. Drawn by game_menu.cpp (DrawOnlineTip: the menu's font, whose atlas has the
// row's characters), timed by di_overlay.h.
#pragma once

struct ImGuiIO;

namespace di::tip {

struct Text {
  const char* title;
  const char* line1;
  const char* line2;
};

inline constexpr int kRows = 12;
inline const Text kTexts[kRows] = {
    {"ONLINE CO-OP",
     "Press + and - together to open the port menu. In Profile, choose your GAMERTAG and a server (INTERNET SYSTEM LINK).",
     "The server list shows how many players are online. Players on the same server find each other's games in SYSTEM "
     "LINK."},
    {"COOP EN LIGNE",
     "Appuyez sur + et - ensemble pour ouvrir le menu du portage. Dans Profile, choisissez votre GAMERTAG et un serveur "
     "(INTERNET SYSTEM LINK).",
     "La liste des serveurs indique combien de joueurs sont en ligne. Les joueurs du même serveur trouvent leurs parties "
     "dans SYSTEM LINK."},
    {"ONLINE-KOOP",
     "Drücke + und - gleichzeitig, um das Port-Menü zu öffnen. Wähle unter Profile deinen GAMERTAG und einen Server "
     "(INTERNET SYSTEM LINK).",
     "Die Serverliste zeigt, wie viele Spieler online sind. Spieler auf demselben Server finden die Spiele der anderen "
     "unter SYSTEM LINK."},
    {"CO-OP ONLINE",
     "Premi + e - insieme per aprire il menu del port. In Profile, scegli il tuo GAMERTAG e un server (INTERNET SYSTEM "
     "LINK).",
     "L'elenco dei server mostra quanti giocatori sono online. I giocatori sullo stesso server trovano le partite degli "
     "altri in SYSTEM LINK."},
    {"COOPERATIVO EN LÍNEA",
     "Pulsa + y - a la vez para abrir el menú del port. En Profile, elige tu GAMERTAG y un servidor (INTERNET SYSTEM "
     "LINK).",
     "La lista de servidores muestra cuántos jugadores hay en línea. Los jugadores del mismo servidor encuentran las "
     "partidas de los demás en SYSTEM LINK."},
    {"KOOPERACJA ONLINE",
     "Naciśnij jednocześnie + i -, aby otworzyć menu portu. W zakładce Profile wybierz swój GAMERTAG i serwer (INTERNET "
     "SYSTEM LINK).",
     "Lista serwerów pokazuje, ilu graczy jest online. Gracze na tym samym serwerze znajdują swoje gry w SYSTEM LINK."},
    {"КООПЕРАТИВ ПО СЕТИ",
     "Нажмите + и - одновременно, чтобы открыть меню порта. Во вкладке Profile выберите свой GAMERTAG и сервер (INTERNET "
     "SYSTEM LINK).",
     "В списке серверов видно, сколько игроков в сети. Игроки на одном сервере находят игры друг друга в SYSTEM LINK."},
    {"CO-OP ONLINE",
     "Aperte + e - juntos para abrir o menu do port. Em Profile, escolha seu GAMERTAG e um servidor (INTERNET SYSTEM "
     "LINK).",
     "A lista de servidores mostra quantos jogadores estão online. Jogadores no mesmo servidor encontram as partidas uns "
     "dos outros em SYSTEM LINK."},
    {"オンライン協力プレイ",
     "+と-を同時に押すと移植版メニューが開きます。ProfileでGAMERTAGとサーバー（INTERNET SYSTEM LINK）を選んでください。",
     "サーバー一覧には各サーバーのオンライン人数が表示されます。同じサーバーのプレイヤー同士はSYSTEM LINKでお互いのゲームを見つけられます。"},
    {"온라인 협동 플레이",
     "+와 -를 함께 누르면 포트 메뉴가 열립니다. Profile에서 GAMERTAG과 서버(INTERNET SYSTEM LINK)를 선택하세요.",
     "서버 목록에 접속 중인 플레이어 수가 표시됩니다. 같은 서버의 플레이어끼리 SYSTEM LINK에서 서로의 게임을 찾을 수 있습니다."},
    {"ONLINE CO-OP",
     "Press + and - together to open the port menu. In Profile, choose your GAMERTAG and a server (INTERNET SYSTEM LINK).",
     "The server list shows how many players are online. Players on the same server find each other's games in SYSTEM "
     "LINK."},
    {"ONLINE CO-OP",
     "Press + and - together to open the port menu. In Profile, choose your GAMERTAG and a server (INTERNET SYSTEM LINK).",
     "The server list shows how many players are online. Players on the same server find each other's games in SYSTEM "
     "LINK."},
};

}  // namespace di::tip

namespace blur {
// game_menu.cpp: the notice, top right, in the language the menu's fonts were made for. alpha 0-1 (the fade).
void DrawOnlineTip(ImGuiIO& io, float alpha);
}  // namespace blur

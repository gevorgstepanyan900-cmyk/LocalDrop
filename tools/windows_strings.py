# Source of all texts of the Windows program (English, Armenian, Russian).
# `python3 tools/windows_strings.py` writes windows/src/strings_win.h (run it after editing a text).
# The printf placeholders must be the same, in the same order, in all languages.
import os, re

ORDER = ['devices', 'sendFiles', 'sendFolder', 'ipHint', 'add', 'cancel', 'devName', 'saveTo', 'browse', 'open', 'autoAccept', 'ready', 'pickDevice', 'busy', 'sending', 'receiving', 'ask', 'trustAsk', 'sentOk', 'receivedOk', 'declined', 'failed', 'cancelled', 'nothing', 'noConnect', 'listenFail', 'menuOpen', 'menuExit', 'askTitle', 'items', 'badIp', 'noPeers', 'dropHere', 'folderPick', 'skipped', 'fwButton', 'fwLog', 'connFrom', 'fwAsk', 'pullFrom', 'hintTitle', 'hint1', 'hint2', 'hint3', 'hintReceive', 'gotIt', 'settings', 'language', 'langAuto', 'logTitle', 'thisPc']

STRINGS = {
 "devices": {
  "en": "Devices on this Wi-Fi",
  "hy": "Սարքերը այս Wi-Fi ցանցում",
  "ru": "Устройства в этой сети Wi-Fi"
 },
 "sendFiles": {
  "en": "Send files",
  "hy": "Ուղարկել ֆայլեր",
  "ru": "Отправить файлы"
 },
 "sendFolder": {
  "en": "Send folder",
  "hy": "Ուղարկել թղթապանակ",
  "ru": "Отправить папку"
 },
 "ipHint": {
  "en": "IP address (if a device is not listed)",
  "hy": "IP հասցե (եթե սարքը չկա ցանկում)",
  "ru": "IP-адрес (если устройства нет в списке)"
 },
 "add": {
  "en": "Add",
  "hy": "Ավելացնել",
  "ru": "Добавить"
 },
 "cancel": {
  "en": "Cancel",
  "hy": "Չեղարկել",
  "ru": "Отмена"
 },
 "devName": {
  "en": "Device name",
  "hy": "Սարքի անունը",
  "ru": "Имя устройства"
 },
 "saveTo": {
  "en": "Save received files to",
  "hy": "Ընդունված ֆայլերը պահել այստեղ",
  "ru": "Куда сохранять полученные файлы"
 },
 "browse": {
  "en": "Change",
  "hy": "Փոխել",
  "ru": "Изменить"
 },
 "open": {
  "en": "Open",
  "hy": "Բացել",
  "ru": "Открыть"
 },
 "autoAccept": {
  "en": "Accept automatically from trusted devices",
  "hy": "Ավտոմատ ընդունել վստահելի սարքերից",
  "ru": "Принимать автоматически от доверенных устройств"
 },
 "ready": {
  "en": "Ready",
  "hy": "Պատրաստ է",
  "ru": "Готово к работе"
 },
 "pickDevice": {
  "en": "Select a device in the list first.",
  "hy": "Նախ ընտրեք սարքը ցանկում։",
  "ru": "Сначала выберите устройство в списке."
 },
 "busy": {
  "en": "Another transfer is running.",
  "hy": "Մի այլ փոխանցում աշխատում է։",
  "ru": "Уже идёт другая передача."
 },
 "sending": {
  "en": "Sending to %ls: %ls  %d%%  %ls/s",
  "hy": "Ուղարկվում է %ls-ին: %ls  %d%%  %ls/վ",
  "ru": "Отправка (%ls): %ls  %d%%  %ls/с"
 },
 "receiving": {
  "en": "Receiving from %ls: %ls  %d%%  %ls/s",
  "hy": "Ընդունվում է %ls-ից: %ls  %d%%  %ls/վ",
  "ru": "Получение (%ls): %ls  %d%%  %ls/с"
 },
 "ask": {
  "en": "%ls (%ls) wants to send you %d item(s), %ls.\n\nAccept?",
  "hy": "%ls-ը (%ls) ուզում է ուղարկել %d բաղադրիչ, %ls։\n\nԸնդունեմ։",
  "ru": "%ls (%ls) хочет отправить вам: %d шт., %ls.\n\nПринять?"
 },
 "trustAsk": {
  "en": "Always accept from this device without asking?",
  "hy": "Միշտ ընդունել այս սարքից, առանց հարցնելու։",
  "ru": "Всегда принимать с этого устройства без вопросов?"
 },
 "sentOk": {
  "en": "Sent to %ls: %d file(s), %ls",
  "hy": "Ուղարկվեց %ls-ին: %d ֆայլ, %ls",
  "ru": "Отправлено (%ls): файлов %d, %ls"
 },
 "receivedOk": {
  "en": "Received from %ls: %d file(s), %ls",
  "hy": "Ընդունվեց %ls-ից: %d ֆայլ, %ls",
  "ru": "Получено (%ls): файлов %d, %ls"
 },
 "declined": {
  "en": "%ls declined the transfer",
  "hy": "%ls-ը մերժեց փոխանցումը",
  "ru": "Устройство %ls отклонило передачу"
 },
 "failed": {
  "en": "Failed (%ls)",
  "hy": "Չհաջողվեց (%ls)",
  "ru": "Не удалось (%ls)"
 },
 "cancelled": {
  "en": "Cancelled",
  "hy": "Չեղարկվեց",
  "ru": "Отменено"
 },
 "nothing": {
  "en": "Nothing to send",
  "hy": "Ուղարկելու բան չկա",
  "ru": "Нечего отправлять"
 },
 "noConnect": {
  "en": "Cannot connect to %ls",
  "hy": "%ls-ին հնարավոր չէ կապվել",
  "ru": "Не удалось подключиться к %ls"
 },
 "listenFail": {
  "en": "Cannot receive: the network port is in use",
  "hy": "Չի հաջողվել ընդունել. ցանցային պորտը զբաղված է",
  "ru": "Приём невозможен: сетевой порт занят"
 },
 "menuOpen": {
  "en": "Open",
  "hy": "Բացել",
  "ru": "Открыть"
 },
 "menuExit": {
  "en": "Exit",
  "hy": "Ելք",
  "ru": "Выход"
 },
 "askTitle": {
  "en": "Incoming files",
  "hy": "Եկակ ֆայլեր",
  "ru": "Входящие файлы"
 },
 "items": {
  "en": "item(s)",
  "hy": "բաղադրիչ",
  "ru": "шт."
 },
 "badIp": {
  "en": "Wrong IP address",
  "hy": "IP հասցեն սխալ է",
  "ru": "Неверный IP-адрес"
 },
 "noPeers": {
  "en": "No devices yet. Open LocalDrop on your phone (same Wi-Fi): it will appear here.",
  "hy": "Դեռ սարքեր չկան։ Բացեք LocalDrop-ը հեռախոսում (նույն Wi-Fi)՝ այն կհայտնվի այստեղ։",
  "ru": "Устройств пока нет. Откройте LocalDrop на телефоне (та же сеть Wi-Fi), и оно появится здесь."
 },
 "dropHere": {
  "en": "Drop files or folders here",
  "hy": "Թողնեք ֆայլեր կամ թղթապանակներ այստեղ",
  "ru": "Перетащите файлы или папки сюда"
 },
 "folderPick": {
  "en": "Choose the folder for received files",
  "hy": "Ընտրեք թղթապանակը ընդունված ֆայլերի համար",
  "ru": "Выберите папку для полученных файлов"
 },
 "skipped": {
  "en": "%d item(s) were skipped",
  "hy": "%d բաղադրիչ բաց թողվեց",
  "ru": "Пропущено элементов: %d"
 },
 "fwButton": {
  "en": "Allow in Firewall...",
  "hy": "Թույլատրել Firewall-ում…",
  "ru": "Разрешить в брандмауэре…"
 },
 "fwLog": {
  "en": "Firewall: Windows asks for administrator permission - press Yes in its window.",
  "hy": "Firewall. Windows-ը ադմինիստրատորի թույլտվություն է խնդրում. սեղմեք «Այո» նրա պատուհանում։",
  "ru": "Брандмауэр: Windows запрашивает права администратора. Нажмите «Да» в его окне."
 },
 "connFrom": {
  "en": "Connection from %ls",
  "hy": "Միացում %ls հասցեից",
  "ru": "Подключение с адреса %ls"
 },
 "fwAsk": {
  "en": "To receive files from your phone, Windows must allow LocalDrop through the firewall (for all networks).\n\nAllow it now? Windows will ask for administrator permission.",
  "hy": "Հեռախոսից ֆայլեր ստանալու համար Windows-ը պետք է թույլատրի LocalDrop-ը Firewall-ում (բոլոր ցանցերի համար)։\n\nԹույլատրե՞լ հիմա։ Windows-ը կխնդրի ադմինիստրատորի թույլտվություն։",
  "ru": "Чтобы получать файлы с телефона, Windows должен разрешить LocalDrop в брандмауэре (для всех сетей).\n\nРазрешить сейчас? Windows запросит права администратора."
 },
 "pullFrom": {
  "en": "The phone cannot connect to this PC directly: connecting to %ls instead",
  "hy": "Հեռախոսը չի կարողանում ուղիղ միանալ այս համակարգչին. միանում եմ %ls հասցեին",
  "ru": "Телефон не может подключиться к этому ПК напрямую: подключаюсь к %ls сам"
 },
 "hintTitle": {
  "en": "How it works",
  "hy": "Ինչպես է աշխատում",
  "ru": "Как это работает"
 },
 "hint1": {
  "en": "Open LocalDrop on both devices, connected to the same Wi-Fi.",
  "hy": "Բացեք LocalDrop-ը երկու սարքում՝ միացված նույն Wi-Fi-ին։",
  "ru": "Откройте LocalDrop на обоих устройствах в одной сети Wi-Fi."
 },
 "hint2": {
  "en": "Pick the other device in the list below.",
  "hy": "Ընտրեք մյուս սարքը ներքևի ցանկում։",
  "ru": "Выберите второе устройство в списке ниже."
 },
 "hint3": {
  "en": "Press \"Send files\", or drag files into this window.",
  "hy": "Սեղմեք «Ուղարկել ֆայլեր» կամ քաշեք ֆայլերը այս պատուհանի մեջ։",
  "ru": "Нажмите «Отправить файлы» или перетащите файлы в это окно."
 },
 "hintReceive": {
  "en": "To receive files, just keep LocalDrop open. A question appears: press Yes.",
  "hy": "Ֆայլեր ստանալու համար պարզապես թողեք LocalDrop-ը բաց։ Հարց կհայտնվի՝ սեղմեք «Այո»։",
  "ru": "Чтобы получать файлы, просто держите LocalDrop открытым. Появится вопрос: нажмите «Да»."
 },
 "gotIt": {
  "en": "Got it",
  "hy": "Հասկանալի է",
  "ru": "Понятно"
 },
 "settings": {
  "en": "Settings",
  "hy": "Կարգավորումներ",
  "ru": "Настройки"
 },
 "language": {
  "en": "Language",
  "hy": "Լեզու",
  "ru": "Язык"
 },
 "langAuto": {
  "en": "Automatic",
  "hy": "Ավտոմատ",
  "ru": "Авто"
 },
 "logTitle": {
  "en": "Activity",
  "hy": "Գործողություններ",
  "ru": "Журнал"
 },
 "thisPc": {
  "en": "This PC",
  "hy": "Այս համակարգիչը",
  "ru": "Этот ПК"
 }
}


def esc(t):
    out = ''
    for c in t:
        if c == '\n':
            out += '\\n'
        elif c == '"':
            out += '\\"'
        elif c == '\\':
            out += '\\\\'
        elif ord(c) < 128:
            out += c
        else:
            out += '\\u%04X' % ord(c)
    return out


def main():
    for k in ORDER:
        ph = [re.findall(r'%(?:ls|d|s)', STRINGS[k][lang]) for lang in ('en', 'hy', 'ru')]
        assert ph[0] == ph[1] == ph[2], ('placeholders differ', k, ph)
    h = ['// Generated by tools/windows_strings.py - do not edit by hand.', '#pragma once', '', 'struct Str {']
    h.append('  const wchar_t ' + ', '.join('*' + k for k in ORDER) + ';')
    h.append('};')
    for lang in ('en', 'hy', 'ru'):
        h.append('static const Str %s = {' % lang.upper())
        h.append(',\n'.join('    L"%s"' % esc(STRINGS[k][lang]) for k in ORDER))
        h.append('};')
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'windows', 'src', 'strings_win.h')
    open(path, 'w', encoding='utf-8').write('\n'.join(h) + '\n')
    print('strings_win.h:', len(ORDER), 'strings x 3 languages')


if __name__ == '__main__':
    main()

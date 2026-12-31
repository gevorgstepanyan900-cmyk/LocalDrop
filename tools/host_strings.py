# Source of all texts of the Windows host (English, Armenian, Russian). `python3 tools/host_strings.py` writes host/src/host_strings.h.
# The printf placeholders (%ls %d) must be the same, in the same order, in all languages.
import os, re

S = {
 'readyTitle': ('Ready to connect', 'Պատրաստ է միանալու', 'Готов к подключению'),
 'readySub': ('On your phone open LocalDesk and tap this PC.', 'Հեռախոսում բացեք LocalDesk-ը և սեղմեք այս համակարգչի վրա։', 'На телефоне откройте LocalDesk и нажмите на этот компьютер.'),
 'pinLabel': ('PIN (enter it on the phone the first time)', 'PIN (մուտքագրեք հեռախոսում առաջին անգամ)', 'PIN (введите на телефоне при первом подключении)'),
 'newPin': ('New PIN', 'Նոր PIN', 'Новый PIN'),
 'connectedTitle': ('Connected: %ls', 'Միացված է՝ %ls', 'Подключено: %ls'),
 'connectedSub': ('This PC is being controlled from the phone.', 'Համակարգիչը կառավարվում է հեռախոսից։', 'Компьютером управляют с телефона.'),
 'disconnect': ('Disconnect', 'Անջատել', 'Отключить'),
 'hintTitle': ('How to connect', 'Ինչպես միանալ', 'Как подключиться'),
 'hint1': ('Install LocalDesk on your Android phone and connect it to the same Wi-Fi as this PC.', 'Տեղադրեք LocalDesk-ը Android հեռախոսում և միացրեք այն այս համակարգչի Wi-Fi-ին։', 'Установите LocalDesk на Android-телефон и подключите его к той же сети Wi-Fi, что и этот ПК.'),
 'hint2': ('Open it and tap this PC. If it does not connect, press Connect next to the phone here.', 'Բացեք այն և սեղմեք այս համակարգչի վրա։ Եթե չմիանա, այստեղ սեղմեք «Միանալ»՝ հեռախոսի կողքին։', 'Откройте приложение и нажмите на этот ПК. Если не подключается, нажмите здесь «Подключить» рядом с телефоном.'),
 'hint3': ('Enter the PIN shown here (only the first time). Then you see and control the screen.', 'Մուտքագրեք այստեղ երևացող PIN-ը (միայն առաջին անգամ)։ Հետո կտեսնեք և կկառավարեք էկրանը։', 'Введите PIN с этого экрана (только в первый раз). После этого вы увидите экран и сможете им управлять.'),
 'gotIt': ('Got it', 'Հասկանալի է', 'Понятно'),
 'settings': ('Settings', 'Կարգավորումներ', 'Настройки'),
 'devName': ('PC name', 'Համակարգչի անունը', 'Имя компьютера'),
 'language': ('Language', 'Լեզու', 'Язык'),
 'langAuto': ('Automatic', 'Ավտոմատ', 'Авто'),
 'autostart': ('Start with Windows', 'Գործարկել Windows-ի հետ', 'Запускать вместе с Windows'),
 'adminBtn': ('Control administrator programs...', 'Կառավարել ադմինիստրատորի ծրագրերը…', 'Управлять программами администратора…'),
 'adminOn': ('Running as administrator: all programs can be controlled.', 'Աշխատում է ադմինիստրատորի իրավունքներով. բոլոր ծրագրերը կառավարվում են։', 'Работает от имени администратора: можно управлять всеми программами.'),
 'adminAsk': ('Windows lets a program control administrator programs only if it runs as administrator too.\n\nRestart LocalDesk with administrator rights now?', 'Windows-ը թույլ է տալիս կառավարել ադմինիստրատորի ծրագրերը միայն եթե այս ծրագիրն էլ ադմինիստրատորի իրավունքներով է աշխատում։\n\nՎերագործարկե՞լ հիմա։', 'Windows разрешает управлять программами администратора, только если и LocalDesk запущен от имени администратора.\n\nПерезапустить сейчас?'),
 'fwButton': ('Allow in Firewall...', 'Թույլատրել Firewall-ում…', 'Разрешить в брандмауэре…'),
 'fwAsk': ('For the phone to connect, Windows must allow LocalDesk through the firewall (for all networks).\n\nAllow it now? Windows will ask for administrator permission.', 'Հեռախոսի միանալու համար Windows-ը պետք է թույլատրի LocalDesk-ը Firewall-ում (բոլոր ցանցերի համար)։\n\nԹույլատրե՞լ հիմա։ Windows-ը կխնդրի ադմինիստրատորի թույլտվություն։', 'Чтобы телефон мог подключиться, Windows должен разрешить LocalDesk в брандмауэре (для всех сетей).\n\nРазрешить сейчас? Windows запросит права администратора.'),
 'fwLog': ('Firewall: press Yes in the Windows window.', 'Firewall. Սեղմեք «Այո» Windows-ի պատուհանում։', 'Брандмауэр: нажмите «Да» в окне Windows.'),
 'remembered': ('Remembered phones: %d', 'Հիշված հեռախոսներ՝ %d', 'Запомненных телефонов: %d'),
 'forgetAll': ('Forget all', 'Մոռանալ բոլորը', 'Забыть все'),
 'logTitle': ('Activity', 'Գործողություններ', 'Журнал'),
 'loginOk': ('%ls logged in', '%ls-ը մուտք գործեց', '%ls: вход выполнен'),
 'badPin': ('Wrong PIN from %ls', 'Սխալ PIN %ls հասցեից', 'Неверный PIN с адреса %ls'),
 'lockedLog': ('%ls is locked for %d s after wrong PINs', '%ls-ը արգելափակված է %d վ սխալ PIN-երի պատճառով', '%ls заблокирован на %d с из-за неверных PIN'),
 'unknownDev': ('An unknown phone tried to log in without the PIN (%ls)', 'Անհայտ հեռախոս փորձեց մուտք գործել առանց PIN-ի (%ls)', 'Неизвестный телефон пытался войти без PIN (%ls)'),
 'ended': ('The phone disconnected', 'Հեռախոսն անջատվեց', 'Телефон отключился'),
 'replacedLog': ('A new login from %ls: the previous phone is disconnected', 'Նոր մուտք %ls հասցեից. նախորդ հեռախոսն անջատվում է', 'Новый вход с адреса %ls: предыдущий телефон отключается'),
 'note': ('Windows security screens (UAC prompts, the lock screen, Ctrl+Alt+Del) cannot be shown or controlled by a program that runs in your session.', 'Windows-ի անվտանգության էկրանները (UAC, արգելափակման էկրան, Ctrl+Alt+Del) չեն կարող ցուցադրվել կամ կառավարվել նիստի ծրագրով։', 'Экраны безопасности Windows (запросы UAC, экран блокировки, Ctrl+Alt+Del) не может показать или контролировать программа, работающая в вашем сеансе.'),
 'menuOpen': ('Open', 'Բացել', 'Открыть'),
 'secondTitle': ('Second screen', 'Երկրորդ էկրան', 'Второй экран'),
 'secondReady': ('Ready: %dx%d. On the phone press “2nd screen”.', 'Պատրաստ է՝ %dx%d։ Հեռախոսում սեղմեք «2-րդ էկրան»։', 'Готов: %dx%d. На телефоне нажмите «2-й экран».'),
 'bringBack': ('Bring windows back', 'Վերադարձնել պատուհանները', 'Вернуть окна'),
 'vdCanAdd': ('A built-in second screen for the phone: one click, Windows asks for permission once. Virtual display © Amyuni.', 'Ներդրված երկրորդ էկրան հեռախոսի համար. մեկ սեղմում, Windows-ը մեկ անգամ թույլտվություն կխնդրի։ Վիրտուալ էկրան © Amyuni։', 'Встроенный второй экран для телефона: одно нажатие, Windows один раз спросит разрешение. Виртуальный дисплей © Amyuni.'),
 'vdAdd': ('Add the second screen', 'Ավելացնել երկրորդ էկրանը', 'Добавить второй экран'),
 'vdReady': ('The built-in second screen is ready. On the phone press “2nd screen”.', 'Ներդրված երկրորդ էկրանը պատրաստ է։ Հեռախոսում սեղմեք «2-րդ էկրան»։', 'Встроенный второй экран готов. На телефоне нажмите «2-й экран».'),
 'vdTurnOn': ('Turn on now', 'Միացնել հիմա', 'Включить сейчас'),
 'vdOn': ('The built-in second screen is on (%dx%d). It turns off 3 minutes after the phone leaves, unless programs are open there.', 'Երկրորդ էկրանը միացած է (%dx%d)։ Հեռախոսի անջատվելուց 3 րոպե անց կանջատվի, եթե վրան բաց ծրագիր չկա։', 'Второй экран включён (%dx%d). Выключится через 3 минуты после отключения телефона, если на нём нет открытых программ.'),
 'vdTurnOff': ('Turn it off', 'Անջատել էկրանը', 'Выключить экран'),
 'vdOld': ('A second screen needs Windows 10 or 11, or an HDMI dummy plug.', 'Երկրորդ էկրանին պետք է Windows 10 կամ 11, կամ HDMI «խցան»։', 'Для второго экрана нужна Windows 10 или 11, или HDMI-заглушка.'),
 'vdInstalling': ('Installing the second screen: answer Yes in the Windows window', 'Տեղադրվում է երկրորդ էկրանը. Windows-ի պատուհանում սեղմեք «Այո»', 'Устанавливаю второй экран: нажмите «Да» в окне Windows'),
 'vdInstalled': ('The second screen is installed', 'Երկրորդ էկրանը տեղադրված է', 'Второй экран установлен'),
 'vdAdding': ('Turning on the second screen', 'Միացնում եմ երկրորդ էկրանը', 'Включаю второй экран'),
 'vdFail': ('Second screen failed (code %d). See LocalDeskDisplay.log (TEMP)', 'Երկրորդ էկրանը չմիացավ (կոդ %d), տես LocalDeskDisplay.log (TEMP)', 'Второй экран: ошибка %d, см. LocalDeskDisplay.log (TEMP)'),
 'mirrorTitle': ('Phone screen: %ls (double click: full screen)', 'Հեռախոսի էկրանը՝ %ls (կրկնակի սեղմում՝ ամբողջ էկրան)', 'Экран телефона: %ls (двойной щелчок — на весь экран)'),
 'connectedMirrorSub': ('The phone shows its screen here, in a separate window.', 'Հեռախոսը ցույց է տալիս իր էկրանը առանձին պատուհանում։', 'Телефон показывает свой экран в отдельном окне.'),
 'connectedSecondSub': ('The phone works on the second screen only. This screen is not affected.', 'Հեռախոսն աշխատում է միայն երկրորդ էկրանի վրա։ Այս էկրանը չի փոխվում։', 'Телефон работает только на втором экране. Этот экран не затрагивается.'),
 'phonesTitle': ('Phones', 'Հեռախոսներ', 'Телефоны'),
 'phonesNone': ('Open LocalDesk on the phone: it appears here by itself.', 'Հեռախոսում բացեք LocalDesk-ը՝ այն ինքնիրեն կհայտնվի այստեղ։', 'Откройте LocalDesk на телефоне — он появится здесь сам.'),
 'connectBtn': ('Connect', 'Միանալ', 'Подключить'),
 'calling': ('Calling %ls: now tap Connect on the phone', 'Կանչում եմ %ls-ին. հեռախոսում սեղմեք «Միանալ»', 'Вызываю %ls: теперь нажмите «Подключить» на телефоне'),
 'callFail': ('Cannot reach %ls. Keep LocalDesk open on the phone', 'Չի հաջողվում հասնել %ls-ին։ Հեռախոսում բաց պահեք LocalDesk-ը', 'Не удаётся связаться с %ls. Держите LocalDesk открытым на телефоне'),
 'noAnswer': ('%ls did not answer', '%ls-ը չպատասխանեց', '%ls не ответил'),
 'askedBack': ('The phone %ls asks the PC to connect to it', '%ls հեռախոսը խնդրում է միանալ իրեն', 'Телефон %ls просит подключиться к нему'),
 'backFail': ('Cannot connect back to the phone %ls', 'Չի հաջողվում հետ միանալ %ls հեռախոսին', 'Не удаётся подключиться обратно к телефону %ls'),
 'incoming': ('Connection from %ls', 'Կապ %ls հասցեից', 'Подключение с адреса %ls'),
 'menuExit': ('Exit', 'Ելք', 'Выход'),
 'listenFail': ('Cannot accept connections: the network port is used by another program', 'Չի հաջողվում ընդունել կապեր. ցանցային պորտը զբաղված է այլ ծրագրով', 'Невозможно принимать подключения: сетевой порт занят другой программой'),
 'thisPc': ('This PC', 'Այս համակարգիչը', 'Этот ПК'),
 'ipNone': ('not connected to a network', 'ցանցին միացված չէ', 'нет подключения к сети'),
 'balloon': ('%ls is controlling this PC', '%ls-ը կառավարում է այս համակարգիչը', '%ls управляет этим компьютером'),
}
ORDER = list(S.keys())


def esc(t):
    out = ''
    for c in t:
        if c == '\n': out += '\\n'
        elif c == '"': out += '\\"'
        elif c == '\\': out += '\\\\'
        elif ord(c) < 128: out += c
        else: out += '\\u%04X' % ord(c)
    return out


def main():
    for k in ORDER:
        ph = [re.findall(r'%(?:ls|d|s)', S[k][i]) for i in range(3)]
        assert ph[0] == ph[1] == ph[2], ('placeholders differ', k, ph)
    h = ['// Generated by tools/host_strings.py - do not edit by hand.', '#pragma once', '', 'struct HStr {']
    h.append('  const wchar_t ' + ', '.join('*' + k for k in ORDER) + ';')
    h.append('};')
    for i, lang in enumerate(('EN', 'HY', 'RU')):
        h.append('static const HStr %s = {' % lang)
        h.append(',\n'.join('    L"%s"' % esc(S[k][i]) for k in ORDER))
        h.append('};')
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'host', 'src', 'host_strings.h')
    open(path, 'w', encoding='utf-8').write('\n'.join(h) + '\n')
    print('host_strings.h:', len(ORDER), 'strings x 3 languages')


if __name__ == '__main__':
    main()

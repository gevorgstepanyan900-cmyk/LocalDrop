# Source of all texts of the Android app (English, Armenian, Russian). `python3 tools/android_strings.py` writes res/values*/strings.xml.
import os, re

S = [
 ('app_name', 'LocalDesk', 'LocalDesk', 'LocalDesk'),
 ('no_wifi', 'Not connected to Wi-Fi', 'Wi-Fi-ին միացված չէ', 'Нет подключения к Wi-Fi'),
 ('hint_title', 'How to connect', 'Ինչպես միանալ', 'Как подключиться'),
 ('hint_1', 'Install LocalDesk Host on your Windows PC and open it.', 'Տեղադրեք LocalDesk Host-ը Windows համակարգչում և բացեք այն։', 'Установите LocalDesk Host на компьютер с Windows и откройте его.'),
 ('hint_2', 'Connect this phone to the same Wi-Fi as the PC.', 'Միացրեք հեռախոսը համակարգչի Wi-Fi-ին։', 'Подключите телефон к той же сети Wi-Fi, что и компьютер.'),
 ('hint_3', 'Tap your PC below and enter the PIN shown on its screen.', 'Սեղմեք ձեր համակարգչի վրա և մուտքագրեք նրա էկրանին երևացող PIN-ը։', 'Нажмите на свой компьютер ниже и введите PIN с его экрана.'),
 ('got_it', 'Got it', 'Հասկանալի է', 'Понятно'),
 ('pcs_title', 'Computers on this Wi-Fi', 'Համակարգիչները այս Wi-Fi ցանցում', 'Компьютеры в этой сети Wi-Fi'),
 ('no_pcs', 'No computer found yet.\\nOpen LocalDesk Host on the PC: it appears here by itself.', 'Համակարգիչ դեռ չի գտնվել։\\nԲացեք LocalDesk Host-ը համակարգչում՝ այն ինքնիրեն կհայտնվի այստեղ։', 'Компьютеры пока не найдены.\\nОткройте LocalDesk Host на компьютере — он появится здесь сам.'),
 ('add_ip', 'Not listed? Connect by IP address', 'Ցանկում չկա՞։ Միանալ IP հասցեով', 'Нет в списке? Подключиться по IP-адресу'),
 ('ip_hint', 'IP address of the PC, for example 192.168.1.10', 'Համակարգչի IP հասցեն, օրինակ՝ 192.168.1.10', 'IP-адрес компьютера, например 192.168.1.10'),
 ('connect', 'Connect', 'Միանալ', 'Подключить'),
 ('bad_ip', 'Wrong IP address', 'IP հասցեն սխալ է', 'Неверный IP-адрес'),
 ('saved_online', 'Saved, no PIN needed', 'Պահված է, PIN պետք չէ', 'Сохранён, PIN не нужен'),
 ('saved_offline', 'Saved, not seen right now', 'Պահված է, հիմա չի երևում', 'Сохранён, сейчас не виден'),
 ('pin_title_fmt', 'PIN of %1$s', '%1$s-ի PIN-ը', 'PIN компьютера %1$s'),
 ('pin_msg', 'Enter the 6 digits shown in LocalDesk Host on the PC.', 'Մուտքագրեք 6 թվանշանը, որ երևում է համակարգչի LocalDesk Host-ում։', 'Введите 6 цифр, которые показывает LocalDesk Host на компьютере.'),
 ('remember', 'Remember this computer (no PIN next time)', 'Հիշել այս համակարգիչը (հաջորդ անգամ առանց PIN-ի)', 'Запомнить этот компьютер (в следующий раз без PIN)'),
 ('settings', 'Settings', 'Կարգավորումներ', 'Настройки'),
 ('menu', 'Menu', 'Ընտրացանկ', 'Меню'),
 ('language', 'Language', 'Լեզու', 'Язык'),
 ('lang_auto', 'Automatic', 'Ավտոմատ', 'Авто'),
 ('phone_name', 'Phone name', 'Հեռախոսի անունը', 'Имя телефона'),
 ('touch_mode', 'Mouse', 'Մկնիկ', 'Мышь'),
 ('mode_touchpad', 'Touchpad (recommended)', 'Թաչպադ (խորհուրդ ենք տալիս)', 'Тачпад (рекомендуется)'),
 ('mode_direct', 'Direct touch', 'Ուղիղ հպում', 'Прямое касание'),
 ('speed', 'Pointer speed', 'Կուրսորի արագություն', 'Скорость курсора'),
 ('speed_slow', 'Slow', 'Դանդաղ', 'Медленно'),
 ('speed_normal', 'Normal', 'Սովորական', 'Обычная'),
 ('speed_fast', 'Fast', 'Արագ', 'Быстро'),
 ('quality', 'Picture', 'Պատկեր', 'Картинка'),
 ('q_best', 'Best quality', 'Լավագույն որակ', 'Лучшее качество'),
 ('q_balanced', 'Balanced', 'Հավասարակշռված', 'Сбалансированно'),
 ('q_fast', 'Fastest (smaller picture)', 'Ամենաարագ (փոքր պատկեր)', 'Быстрее всего (картинка меньше)'),
 ('forget_all', 'Forget saved computers', 'Մոռանալ պահված համակարգիչները', 'Забыть сохранённые компьютеры'),
 ('forgotten', 'Saved computers forgotten', 'Պահված համակարգիչները մոռացվեցին', 'Сохранённые компьютеры удалены'),
 ('save', 'Save', 'Պահել', 'Сохранить'),
 ('connecting', 'Connecting…', 'Միանում եմ…', 'Подключение…'),
 ('err_bad_pin', 'Wrong PIN.', 'Սխալ PIN։', 'Неверный PIN.'),
 ('err_locked_fmt', 'Too many wrong PINs. Wait %1$d seconds.', 'Չափից շատ սխալ PIN։ Սպասեք %1$d վայրկյան։', 'Слишком много неверных PIN. Подождите %1$d с.'),
 ('err_unknown', 'The PC no longer remembers this phone. Enter the PIN again.', 'Համակարգիչը այլևս չի հիշում այս հեռախոսը։ Նորից մուտքագրեք PIN-ը։', 'Компьютер больше не помнит этот телефон. Введите PIN снова.'),
 ('err_busy', 'Another phone is controlling this PC right now.', 'Այս պահին մեկ այլ հեռախոս է կառավարում համակարգիչը։', 'Сейчас этим компьютером управляет другой телефон.'),
 ('err_unreachable', 'Cannot reach the PC from the phone. Easiest way: go back, keep this app open, and on the PC press Connect next to this phone.', 'Հեռախոսից չի հաջողվում հասնել համակարգչին։ Ամենահեշտ ձևը. վերադարձեք, ծրագիրը բաց պահեք և համակարգչում սեղմեք «Միանալ» այս հեռախոսի կողքին։', 'Телефон не может связаться с компьютером. Проще всего: вернитесь назад, не закрывайте приложение и на компьютере нажмите «Подключить» рядом с этим телефоном.'),
 ('call_hint', 'Not connecting? Keep this screen open and press Connect next to this phone on the PC.', 'Չի՞ միանում։ Այս էկրանը բաց պահեք և համակարգչում սեղմեք «Միանալ» այս հեռախոսի կողքին։', 'Не подключается? Оставьте этот экран открытым и нажмите на компьютере «Подключить» рядом с этим телефоном.'),
 ('call_title_fmt', '%1$s is calling', '%1$s համակարգիչը կանչում է', 'Компьютер %1$s вызывает'),
 ('detail_direct', 'Direct connection: %1$s', 'Ուղիղ կապ՝ %1$s', 'Прямое подключение: %1$s'),
 ('detail_back', 'Connect back: the PC did not answer', 'Հետ միացում՝ համակարգիչը չպատասխանեց', 'Обратное подключение: компьютер не ответил'),
 ('detail_addr', 'PC %1$s · phone %2$s · v%3$s', 'Համակարգիչ %1$s · հեռախոս %2$s · v%3$s', 'ПК %1$s · телефон %2$s · v%3$s'),
 ('err_closed', 'The connection was lost.', 'Կապն ընդհատվեց։', 'Соединение прервано.'),
 ('try_again', 'Try again', 'Նորից փորձել', 'Повторить'),
 ('close', 'Close', 'Փակել', 'Закрыть'),
 ('btn_keyboard', 'Keyboard', 'Ստեղնաշար', 'Клавиатура'),
 ('btn_keys', 'Keys', 'Ստեղներ', 'Клавиши'),
 ('btn_right', 'Right click', 'Աջ կոճակ', 'Правый щелчок'),
 ('btn_touchpad', 'Touchpad', 'Թաչպադ', 'Тачпад'),
 ('btn_direct', 'Direct', 'Ուղիղ', 'Прямое'),
 ('second_title', 'Second screen', 'Երկրորդ էկրան', 'Второй экран'),
 ('mode_title', 'What do you want to do?', 'Ի՞նչ եք ուզում անել', 'Что вы хотите сделать?'),
 ('mode_main', 'Control the main screen', 'Կառավարել հիմնական էկրանը', 'Управлять основным экраном'),
 ('mode_second', 'Use as a second screen', 'Օգտագործել որպես երկրորդ էկրան', 'Использовать как второй экран'),
 ('mode_mirror', 'Show this phone on the PC', 'Ցույց տալ հեռախոսի էկրանը համակարգչում', 'Показать экран телефона на компьютере'),
 ('btn_screen_main', 'Screen: main', 'Էկրան՝ հիմնական', 'Экран: основной'),
 ('btn_screen_second', 'Screen: second', 'Էկրան՝ 2-րդ', 'Экран: второй'),
 ('window_to_main', 'Window → main', 'Պատուհան → հիմնական', 'Окно → на основной'),
 ('window_to_second', 'Window → 2nd', 'Պատուհան → 2-րդ', 'Окно → на второй'),
 ('second_prepare', 'Preparing the second screen…', 'Պատրաստում եմ երկրորդ էկրանը…', 'Готовлю второй экран…'),
 ('second_missing', 'The PC could not give a second screen. On the PC, in LocalDesk Host, press “Add the second screen” (once, Windows 10 or 11). For Windows 7 or 8 use an HDMI dummy plug.', 'Համակարգիչը երկրորդ էկրան չկարողացավ տալ։ Համակարգչում՝ LocalDesk Host-ի պատուհանում, սեղմեք «Ավելացնել երկրորդ էկրանը» (մեկ անգամ, Windows 10 կամ 11)։ Windows 7 կամ 8-ի համար օգտագործեք HDMI «խցան»։', 'Компьютер не смог дать второй экран. На компьютере в LocalDesk Host нажмите «Добавить второй экран» (один раз, Windows 10 или 11). Для Windows 7 или 8 используйте HDMI-заглушку.'),
 ('second_removed', 'The second screen was switched off. Nothing is done on the main screen.', 'Երկրորդ էկրանն անջատվեց։ Հիմնական էկրանի վրա ոչինչ չի արվում։', 'Второй экран выключили. На основном экране ничего не делается.'),
 ('mirror_running', 'This phone is shown on %1$s', 'Հեռախոսի էկրանը ցուցադրվում է %1$s-ում', 'Экран телефона показывается на %1$s'),
 ('mirror_stop', 'Stop', 'Դադարեցնել', 'Остановить'),
 ('mirror_failed', 'Could not show the screen: %1$s', 'Չհաջողվեց ցույց տալ էկրանը՝ %1$s', 'Не удалось показать экран: %1$s'),
 ('mirror_denied', 'Screen capture was not allowed', 'Էկրանի ցուցադրումը չթույլատրվեց', 'Захват экрана не разрешён'),
 ('mirror_channel', 'Screen sharing', 'Էկրանի ցուցադրում', 'Трансляция экрана'),
 ('btn_fit', 'Fit screen', 'Ամբողջ էկրան', 'По размеру'),
 ('btn_screen', 'Monitor %1$d', 'Մոնիտոր %1$d', 'Монитор %1$d'),
 ('btn_quality', 'Picture', 'Պատկեր', 'Картинка'),
 ('btn_help', 'Help', 'Օգնություն', 'Помощь'),
 ('btn_disconnect', 'Disconnect', 'Անջատել', 'Отключить'),
 ('act_taskmgr', 'Task Manager', 'Առաջադրանքներ', 'Диспетчер задач'),
 ('act_desktop', 'Show desktop', 'Աշխատասեղան', 'Рабочий стол'),
 ('act_switch', 'Switch window', 'Փոխել պատուհանը', 'Сменить окно'),
 ('act_close', 'Close window', 'Փակել պատուհանը', 'Закрыть окно'),
 ('help_title', 'How to control the PC', 'Ինչպես կառավարել համակարգիչը', 'Как управлять компьютером'),
 ('help_touchpad', 'Move: drag one finger\\nClick: tap\\nRight click: hold still, or tap with two fingers\\nDrag: tap twice and hold, then move\\nScroll: drag two fingers\\nZoom: pinch with two fingers\\nMiddle click: tap with three fingers\\nType: the Keyboard button', 'Շարժել՝ քաշեք մեկ մատով\\nՍեղմել՝ հպեք\\nԱջ կոճակ՝ պահեք մատը անշարժ կամ հպեք երկու մատով\\nՔաշել՝ երկու անգամ հպեք ու պահեք, հետո շարժեք\\nՈլորել՝ քաշեք երկու մատով\\nԽոշորացնել՝ բացեք երկու մատները\\nՄիջին կոճակ՝ հպեք երեք մատով\\nԳրել՝ «Ստեղնաշար» կոճակը', 'Двигать: ведите одним пальцем\\nЩелчок: коснитесь\\nПравый щелчок: удерживайте палец или коснитесь двумя\\nПеретащить: коснитесь дважды, удерживайте и ведите\\nПрокрутка: ведите двумя пальцами\\nМасштаб: разведите два пальца\\nСредний щелчок: коснитесь тремя пальцами\\nПечатать: кнопка «Клавиатура»'),
 ('help_direct', 'Click: tap where you want to click\\nDrag: drag from that place\\nRight click: hold still\\nScroll and zoom: two fingers', 'Սեղմել՝ հպեք այնտեղ, ուր ուզում եք\\nՔաշել՝ քաշեք այդ տեղից\\nԱջ կոճակ՝ պահեք մատը անշարժ\\nՈլորել և խոշորացնել՝ երկու մատով', 'Щелчок: коснитесь нужного места\\nПеретащить: ведите с этого места\\nПравый щелчок: удерживайте палец\\nПрокрутка и масштаб: два пальца'),
 ('latency_fmt', '%1$d ms', '%1$d մվ', '%1$d мс'),
]


def main():
    res = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'android', 'app', 'src', 'main', 'res')
    for row in S:
        ph = [sorted(re.findall(r'%\d+\$[sd]', row[i])) for i in (1, 2, 3)]
        assert ph[0] == ph[1] == ph[2], ('placeholders differ', row[0], ph)
    for i, folder in ((1, 'values'), (2, 'values-hy'), (3, 'values-ru')):
        out = ['<?xml version="1.0" encoding="utf-8"?>', '<resources>']
        for row in S:
            v = row[i].replace('&', '&amp;').replace('<', '&lt;')
            v = re.sub(r"(?<!\\)'", r"\\'", v)
            v = re.sub(r'(?<!\\)"', r'\\"', v)
            out.append('    <string name="%s">%s</string>' % (row[0], v))
        out.append('</resources>')
        os.makedirs(os.path.join(res, folder), exist_ok=True)
        open(os.path.join(res, folder, 'strings.xml'), 'w', encoding='utf-8').write('\n'.join(out) + '\n')
    print(len(S), 'strings x 3 languages')


if __name__ == '__main__':
    main()

<img src="docs/icon.png" width="128" alt="Логотип MD Reader">

# MD Reader

**Блокнот для Markdown**

Читайте и редактируйте Markdown в Windows. При переключении между просмотром и исходным текстом сохраняются выделение и положение курсора.

Минималистичный интерфейс: только основные функции и ничего лишнего.

[![MD Reader 1.2](https://img.shields.io/badge/release-1.2-057093)](https://github.com/akkawa/MD-Reader/releases/tag/v1.2.0.0)
![Windows x64](https://img.shields.io/badge/Windows-x64-0078D4)
![Язык программирования: C](https://img.shields.io/badge/language-C-475569?logo=c&logoColor=white)
![Интерфейс: Win32 + RichEdit](https://img.shields.io/badge/UI-Win32_%2B_RichEdit-057093)
![Без установки: один EXE-файл](https://img.shields.io/badge/portable-single_EXE-475569)
[![ZIP 118 КиБ](https://img.shields.io/badge/ZIP-118_KiB-237D51)](https://github.com/akkawa/MD-Reader/releases/download/v1.2.0.0/MDReader-1.2-win-x64.zip)
[![MIT](https://img.shields.io/badge/license-MIT-475569)](LICENSE)

**[Скачать для Windows x64](https://github.com/akkawa/MD-Reader/releases/download/v1.2.0.0/MDReader-1.2-win-x64.zip)** · [Что нового](CHANGELOG-ru.md) · [English](README.md)

## От чтения к правке

В заметках к фотопрогулке 300 строк. Исправить нужно одно слово: встречаемся у **южного** входа в парк. А в тексте до сих пор написано «северного».

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/ru/view-dark.png">
  <img src="docs/ru/view-light.png" alt="Просмотр в MD Reader: в разделе «Утро у реки» выделено слово «северного», строка 108.">
</picture>

Выделите «северного» и нажмите **Редактировать**. В режиме просмотра это строка 108, в исходнике — 215. Выделено по-прежнему только слово. Напечатайте «южного» — звёздочки останутся на месте, и текст сохранит полужирное начертание.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/ru/edit-dark.png">
  <img src="docs/ru/edit-light.png" alt="Редактор MD Reader: на строке 215 выделено то же слово «северного» внутри разметки **северного входа**.">
</picture>

Нажмите **Просмотр** и продолжайте читать с того же места. Даже если вы просто прокрутили документ и нигде не щёлкнули, искать свой абзац заново не придётся.

## Возможности

- **Просмотр.** В документе видны заголовки, цитаты, таблицы, списки задач и блоки кода. По ссылкам можно переходить к разделам и другим Markdown-файлам.
- **Редактирование.** Панель форматирования появляется только на время правки. С её помощью можно превратить несколько строк в список задач или вставить ссылку.
- **Поиск.** В режиме просмотра поиск идёт по видимому тексту, в редакторе — ещё и по адресам ссылок и разметке. Выделите слово и нажмите **Ctrl+F** — оно уже в поле поиска.
- **Тема и язык.** По умолчанию тема меняется вместе с темой Windows. Можно выбрать светлую или тёмную вручную. Если интерфейс Windows на русском, программа тоже откроется на русском, иначе — на английском.

<details>
<summary>Показать маршрут в другой теме</summary>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/ru/route-light.png">
  <img src="docs/ru/route-dark.png" alt="Маршрут в другой теме MD Reader: ссылка на карту, расписание в таблице и выделенная маркером заметка о завтраке.">
</picture>

</details>

## Запуск

Распакуйте архив и запустите `MDReader.exe`. Установка не нужна. Перетащите файл в окно или откройте [пример документа](example/example.md).

Чтобы открывать `.md` двойным щелчком, сначала переместите `MDReader.exe` в постоянную папку, затем выберите его через «Открыть с помощью». Настройки темы и окна хранятся в `HKCU\Software\MDReader`.

| Клавиши | Действие |
| --- | --- |
| Ctrl+O | Открыть файл |
| Ctrl+S | Сохранить изменения |
| Ctrl+V | Вставить текст без форматирования в редакторе |
| Ctrl+F | Найти текст |
| F6 / Shift+F6 | Переключить фокус между документом и панелями инструментов |
| Enter | Перейти к следующему совпадению в окне поиска |
| Esc | Закрыть окно поиска |
| Ctrl+колесо мыши | Изменить масштаб |

В строке состояния видны номер строки в текущем режиме, масштаб, формат конца строки и кодировка. Число символов всегда считается по исходному тексту: в записи `**тест**` восемь символов даже в режиме просмотра.

## Сборка из исходного кода

MD Reader написан на C и использует Win32 и RichEdit. Для сборки нужен [MinGW-w64](https://www.mingw-w64.org/downloads/) для x64. Убедитесь, что `gcc` и `windres` доступны через `PATH`. Откройте командную строку Windows в корне репозитория и выполните:

```bat
build.bat
```

В корне репозитория появится `MDReader.exe`.

[Все версии](https://github.com/akkawa/MD-Reader/releases) · [Обратная связь](https://github.com/akkawa/MD-Reader/issues)

---

Разработка и поддержка — [akkawa](https://github.com/akkawa) при участии OpenAI Codex. Автор исходного проекта [Markdown Reader](https://github.com/luigicpereira/markdown-reader) — Luigi Ciccone. [Лицензия MIT](LICENSE).

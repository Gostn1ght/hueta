# Lost Zone / NetAnomaly — передача проекта Gemini

Срез: **6 декабря 2026, Europe/Moscow**. Документ составлен по рабочим исходникам, Obsidian, фактическим CI и receipts выпуска96. Это инструкция по работе на ПК владельца. Один этот файл не передаёт репозиторий, Obsidian, приватные ключи и доступ к GitHub: если Gemini работает на другом ПК или только в браузере, эти доступы/файлы нужно предоставить отдельно.

## Актуализация после выпуска97

**Текущая поставка — 000097 /2026.12.06.1.** Обновлены клиентская мастер-копия, standalone server/combined addon и J:/LostZone_Work/Lost Zone Server.zip; updater81–84 и real P2P96→97/repeat проверены. Мебель96 включена полностью; описанные ниже RP/UID/HF axes изменения теперь поставлены97. TV/кассеты и игровая приёмка открытых bugs остаются в очереди.

Native135f /Full47572440844/Foundation47572437586; resourcesba799 /47572865628. Master080235b8d/47510768253 и launcher1.3.1 сохранены verified. Manifest `d466c501f94a0d7e6cf41556c764397aa1ad0e970e12d9ab984203c1eb09bace`; server ZIP101 файлов, SHA256 `70b824a6c989a01bed7e4ae4d38cd211acc7db5d81e2870799691a2cbfe9f4e6`.

Текущий завершённый release recipe/receipts: `J:/LostZone_Work/_work/release_20261206_000097_reviewed/release97.py`, `publication.json`, `delivery-final.json`, `launcher-matrix.json`, `launcher-p2p-full.json`. Не запускать выполненные фазы повторно. История96 ниже оставлена как provenance; актуальное состояние отражено в этом блоке и EV-REL-000097/audit262. Для следующего выпуска проверять новый свободный номер, не переиспользовать97.

## 1. Самое важное перед началом

1. Под «базой со всеми задачами» владелец имеет в виду **Obsidian vault**, а не SQLite игроков.
2. Последний фактически установленный и опубликованный выпуск — **000097 / 2026.12.06.1**.
3. Код РП-размещения/UID/коллизии из первоначального среза **поставлен97**; в96 его ещё не было. Последующие изменения проверять отдельно.
4. Клиентская мастер-копия, приложение World Master, сервер локации, лаунчер и сервер раздачи — разные компоненты.
5. Native game/Master builds и native fixtures запускать **только в GitHub Actions**. Локально разрешены безопасные Lua/Python/static/packaging/updater проверки. Не запускать игру, location server, Blender/GPU и native test EXE на ПК владельца; не подделывать `GITHUB_ACTIONS=true`.
6. Не сбрасывать аккаунты, мир, сохранения, leases и текущий worktree ради устранения симптома. Не заменять недостающий оригинальный предмет копией, не доказав допустимость такого восстановления.
7. Пользователь просит автономную работу: выбирать важное по базе, исправлять причины, не спрашивать подтверждение каждого обратимого шага. Если актуальное поручение уже разрешает выпуск — закончить его без повторного вопроса. Закончившийся выпуск96 сам по себе не означает поручение публиковать любую следующую версию.
8. Код/fixture/зелёный CI/поставка и игровая приёмка — разные результаты. Не закрывать весь gameplay task только за компиляцию.

## 2. Рабочий каталог и Git

Родительский каталог среды иногда открывается вместо Git-репозитория:

```text
C:/Users/Mahito/Desktop/NetAnomaly_Engine_Console_2026-09-10/NetAnomaly_Full
```

**Настоящий Git root:**

```text
C:/Users/Mahito/Desktop/NetAnomaly_Engine_Console_2026-09-10/NetAnomaly_Full/engine-restructure
```

Начинать PowerShell-сессию так:

```powershell
Set-Location -LiteralPath 'C:/Users/Mahito/Desktop/NetAnomaly_Engine_Console_2026-09-10/NetAnomaly_Full/engine-restructure'
git status --short
git branch --show-current
git rev-parse HEAD
git remote -v
```

Рабочая ветка: `engine-restructure`. Перед изменениями снова проверить `AGENTS.md` в репозитории и родительских каталогах: отсутствие файла в прошлом не гарантирует его отсутствие сейчас.

GitHub репозиторий фактически: **`Gostn1ght/hueta`**. Настроенный remote `gostn1ght` указывает на старый URL `Gostn1ght/AnomalyMP.git`, который перенаправляет в `hueta`. `origin` сейчас указывает на другой репозиторий — **не использовать его вслепую для push/pull**. У `upstream` — исходный engine fork.

Рабочие команды:

```powershell
git push gostn1ght engine-restructure
gh auth status
gh run list -R Gostn1ght/hueta --branch engine-restructure --limit 10
```

Не печатать токены `gh auth token`. Для API/скачивания token может читаться инструментом в память, без записи в отчёты и вывода.

В рабочем дереве есть важные untracked материалы: `LostZone_Obsidian/`, `LostZone_Obsidian.rar`, `_backups/`, старый русский план. Не делать `git clean`, `git reset --hard`, массовый `git add .` и не удалять их как «мусор». Стейджить только явный список исходников/тестов/отчётов. `.github` имеет ignore-настройки; отслеживаемые workflow продолжают обновляться. Для нового workflow сначала разобраться с ignore, а не удалять его целиком.

Использовать `rg`/`rg --files`. В Windows не передавать wildcard как имя файла: вместо `rg pattern src/xrGame/netcoop*.inc` использовать `rg pattern src/xrGame -g 'netcoop*.inc'`.

## 3. Где база знаний и все задачи

**Рабочий vault:**

```text
C:/Users/Mahito/Desktop/NetAnomaly_Engine_Console_2026-09-10/NetAnomaly_Full/engine-restructure/LostZone_Obsidian
```

Он существует локально и **не входит в обычный Git checkout**. Не путать его с копиями/экспортами в Downloads и старым RAR. RAR не распаковывать поверх действующего vault.

Прочитать в начале:

1. `00-Дашборд.md`.
2. `01-Правила_работы.md`.
3. `02-Статусы_и_проценты.md`.
4. `03-Бэклог.md`.
5. `07-Конфликты_и_устаревшее.md`.
6. `09-Отчёты_нейросетей.md`.
7. `Prompts/Оперативная_память.md`.
8. `Prompts/Порядок_работы_и_память.md`.
9. **`Prompts/Выпуск_всего_проекта.md` — действующий release runbook.**
10. `Inbox/Требования_владельца_2026-11-15.md`, последующие B03–B15 и выбранные Task/Stage/evidence.

Где что:

- `Tasks/` — канонические карточки задач с уникальными ID `TASK-E..-...`, статусом, PASS, следующим шагом, evidence.
- `Stages/` — 13 этапов E00–E12, канонические readiness/status/score_parts.
- **`ВСЕ ЗАДАЧИ.md` — единый пользовательский список с личными галочками.**
- `Tasks/Архив/Реестр_191_исходной_задачи.md` — исторические исходные требования.
- `Inbox/` — сообщения владельца, уточнения, JSON mapping требований.
- `Inbox/Сессии/` — новые датированные отчёты каждого логического захода.
- `Evidence/CI/` — технические доказательства, их границы и receipts.
- `Evidence/Релизы/` — доказательства поставок.
- `Evidence/Игровые_тесты/` — сообщения/скриншоты владельца; это не автоматически build-pinned game PASS.
- `Templates/` — шаблоны задачи, отчёта, evidence и памяти.
- `Карта/` и инструменты — навигация. Владелец уже попросил прекратить эксперименты с графом; существующее оформление не переделывать.

На срезе: 156 текущих задач; 81 open, 73 in_progress, 1 blocked, 1 technical done. Общая доказанная readiness36%, E00=39%, E04=30%. Это не оценка FPS или вероятность отсутствия ошибок. В личных списках сохранены484 checkbox lines; это не484 отдельных текущих task.

Личные галочки не переключать автоматически. Новое техническое evidence не означает, что владелец принял сценарий. Обновлять существующую карточку, а не плодить новую на каждый повтор одного бага. В новой карточке нужен уникальный ID, Stage, PASS, evidence, next_step и ссылка из бэклога.

После обновления знаний:

```powershell
python LostZone_Obsidian/Tools/refresh_map.py
python LostZone_Obsidian/Tools/check_vault.py
```

Обычный `refresh_map.py` поддерживает структуру; **не использовать `--configure` для нового редизайна**. Проверять сохранение прежних строк с галочками до/после. Новые пустые заметки не должны давать ложную ошибку сравнения словаря всех файлов: сравнивать существующие checkbox lines/содержательные записи, а не число ключей всего vault.

## 4. Живые данные игры — отдельная база

На ПК владельца фактический пример:

```text
J:/LostZone/Lost Zone/appdata/master/world.sqlite
```

Это **живой World Master SQLite**, не список задач. В нём и соседнем приватном окружении могут быть мир, аккаунты, персонажи, сессии/маршрутизация и другие чувствительные данные. Не копировать содержимое в Git, публичный ZIP, Markdown или скриншоты отчёта.

Логи локального клиента:

```text
J:/LostZone/Lost Zone/appdata/player/logs/xray_mahito.log
```

Пример лога серверной локации:

```text
J:/LostZone/Lost Zone/appdata/server/logs/xray_srv_l01_escape_mahito.log
```

Пути у хостера на другом ПК могут отличаться. Локальный старый лог не выдавать за его новый запуск. Перед исследованием смотреть размер/mtime/build; свежие копии логов сохранять приватно до их ротации, не публикуя личные данные.

Мировые snapshot используют native `.scop`, Lua `.scoc`, два слота `_a/_b` и committed pointer `.current`. Нативная/Lua часть должны соответствовать одной зафиксированной паре с digest. Не подменять только одну часть, не откатывать произвольно на старый слот ради входа и не стирать резерв оригиналов.

Для диагностики SQLite использовать read-only соединение. Живую согласованную резервную копию SQLite получать штатным backup API/после остановки, а не считать копирование только `.sqlite` при работающем WAL полноценным backup. Ничего не удалять SQL-командой «чтобы смог зайти» без отдельной корректной операции восстановления.

Identity персонажа: **world + account + slot**. Порт/IP — endpoint/профиль. Вход через5446 или location port одного мира не должен создавать другую личность. Не обходить leases/fencing, не объединять игроков по общему IP/NAT.

## 5. Где исходники, оригинальная GAMMA и слои ресурсов

В Git root:

- `src/xrGame/` — gameplay/native netcode.
- `src/xrGame/netcoop.cpp` и включаемые `netcoop_*.inc` — кооперативный код. Они включаются в определённом порядке; это не независимые `.cpp`.
- `src/xrEngine/`, `src/xrCore/`, `src/xrPhysics/`, `src/Layers/` — engine/render/physics.
- `src/xrEngine/netcoop_master/` — native C++ World Master, GUI/authority.
- `scripts/netcoop-overlay/client/` — доставляемые клиентские Lua/configs/assets.
- `scripts/netcoop-overlay/server/` — серверный overlay, authoritative Lua/configs/assets.
- `scripts/check-*.py` и native fixture sources — проверки.
- `scripts/dist/` — clean runtime/standalone packaging/templates.
- `tools/lzpack/` — защищённые архивы, чтение layout и packing.
- `launcher/` — Rust updater/packer, Tauri app, distribution tools.
- `backend/` — другие/reference backend реализации. Их Python PASS **не доказывает C++ Master**.
- `docs/audit/` — инженерная история. Часть старых README/статусов устарела; сверять с actual code/CI/receipt.

Оригинальные/подготовленные игровые scripts/configs рядом:

```text
.../NetAnomaly_Full/gamma-runtime/server
.../NetAnomaly_Full/gamma-runtime/client
C:/Users/Mahito/Desktop/Stalker_GAMMA-main/G.A.M.M.A/modpack_addons
```

Подготовленное дерево может отличаться от **реально поставленного** архива. Для спорного бага искать effective deployed file, с учётом порядка mounts/override.

Ресурсы мастер-копии:

```text
J:/LostZone/Lost Zone/resources
J:/LostZone/Lost Zone/resources/server
```

Используется role aliases v2. Shared/root и роли различаются; серверный каталог монтируется после root. Новые server patches держать в `resources/server`, иначе старый nested override может перекрыть новый root patch. Не копировать server `runtime-layout.json` поверх client metadata.

Защищённые DB0 нельзя рассматривать как произвольные ZIP. Для inspection использовать `tools/lzpack/runtime_layout.py` → `Archive`, `lzpack.verify`, безопасные пути, authentication/CRC и сравнение extracted bytes с source. Значение ключа не печатать.

## 6. Как работать над багом

До изменения проследить:

```text
реальный entrypoint → authoritative owner/writer → persistence
→ RPC/admission → наблюдение другими клиентами
```

Для GAMMA функции найти оригинальный script/config и её условия. Серую кнопку, подпись и local preview нельзя считать исправлением расхода, создания предмета, награды или серверного состояния.

Обычно брать2–4 тесно связанных критерия. Первыми — потеря/дюп вещей и персонажа, restore/reconnect, краши, невозможность входа, урон аномалий, экономические операции. Затем функциональные устройства/крафт/напарники/UI. В базе уже есть все старые и новые требования — не заменять её собственной короткой TODO.

Проверки должны включать положительный путь, отказ, повтор запроса, два разных игрока, смену ID/актора, restart/reconnect/cross-map там, где это требуется. По возможности исполнять actual methods с явно обозначенными boundaries, а не только искать строку в исходнике.

Не срезать C++ fixture «до следующей функции»: новый helper между ними может неожиданно попасть в fixture. Для конкретного метода использовать точное balanced-body extraction. В Windows workflow проверять errorlevel **после каждого** native check; иначе следующий успешный тест скроет предыдущую ошибку.

После логического результата создать новую память сессии: исходные commits/files, owners, команды/exit, run/HEAD, PASS/FAIL/UNKNOWN, границы doubles, что не проверялось, discarded hypotheses, поставка/непоставка, риски и следующий шаг. Не сохранять реальные email/credentials из скриншотов.

Не менять одни файлы одновременно с другим агентом. Пользователь может тестировать96, пока пишется следующий кандидат: не накладывать новый overlay на его live игру в ходе разработки.

## 7. Native CI: точные команды

Push-trigger у workflow ограничен другой веткой (`menu-3d-hideout`), поэтому для `engine-restructure` обычно нужен явный dispatch:

```powershell
git push gostn1ght engine-restructure
gh workflow run lostzone-world-foundation.yml -R Gostn1ght/hueta --ref engine-restructure
gh workflow run lostzone-dx11.yml -R Gostn1ght/hueta --ref engine-restructure
```

Сразу записать созданные run IDs. Проверять:

```powershell
gh run view RUN_ID -R Gostn1ght/hueta --json status,conclusion,headSha,jobs
gh run view RUN_ID -R Gostn1ght/hueta --log-failed
```

Дождаться **completed/success** на нужном SHA. `in_progress`, частичный3/4, cancelled или прежний зелёный run — не финальное доказательство.

- `lostzone-world-foundation.yml` — четыре foundation/native jobs, включая targeted actual-code regressions.
- `lostzone-dx11.yml` — Lua/resource checks, shaders, Windows/native checks, engine DX11 и DX8, matching runtime/symbol outputs.
- `lostzone-master-cpp.yml` — World Master fixtures/production GUI.
- `lostzone-launcher.yml` — Rust launcher, если менялся его код.

Только для новых ресурсов при **доказанно неизменном native `src`**:

```powershell
gh workflow run lostzone-dx11.yml -R Gostn1ght/hueta --ref engine-restructure -f resources_only=true
```

`resources_only` не подтверждает изменённый C++. Shader-only тоже не заменяет DX11/DX8 build. Concurrency может отменить предыдущий Full на той же ветке/наборе inputs; не отменять уже нужную финальную сборку бесконечными dispatch. Native и resource commits могут отличаться, если отдельно доказан пустой diff `src`.

## 8. Артефакты: скачать и проверить, а не просто увидеть зелёную галочку

Список actual artifacts:

```powershell
gh api repos/Gostn1ght/hueta/actions/runs/RUN_ID/artifacts
gh run download RUN_ID -R Gostn1ght/hueta -n ARTIFACT_NAME -D NEW_PRIVATE_DIRECTORY
```

Имена/состав сначала запросить, не угадывать. Full обычно имеет DX11 client-server, DX8-client, build logs; reviewed runtime/symbol ZIP и `native-ci.json` также сохраняются в private draft release с тегом вида `ci-native-RUN_ID-ATTEMPT`.

Проверить минимум:

1. `commit`, `run`, `attempt` metadata соответствуют принятому run.
2. Все нужные jobs и build steps завершились success, включая DX8.
3. SHA256/size загруженных файлов совпадают с metadata; ZIP CRC проходят.
4. Safe/unique archive paths, без `..`/absolute paths/приватных данных.
5. `native-files.json` hashes/size всех runtime files совпадают.
6. DX11 client/server binaries из одной accepted сборки, их ожидаемое равенство подтверждено.
7. EXE ↔ PDB GUID/age совпадают. PDB остаются отдельно от public package.
8. Native archive key соответствует текущим protected resources — только boolean proof, без вывода значения.
9. Статически проверить PE imports/delay imports и реально экспортируемые DLL symbols. Не загружать game DLL в процесс ради проверки.

Для Master `scripts/build-master-production.py` отдельно линкует GUI без `LZM_TEST_FIXTURES`. Нужны `master-production.json`, `fixture_code_linked=false`, реальный `LostZoneMaster.exe` и production PDB. **`LostZoneMasterTest.exe` и переименованный game EXE не заменяют Master.** Имя artifact может содержать Test, но внутри надо брать именно production файл и его metadata.

Для launcher при изменении Rust кода нужен собственный reviewed artifact и настоящая version. Новая игровая версия не означает новую launcher binary version.

## 9. Предыдущая проверенная96 — историческая provenance

Выпуск96: **2026.12.05.2 / 000096**.

- Game native source `9cca9210f2ce2be8109b9e4d0114a215c107db2e`.
- Full CI `47536526057`; Foundation `47536522509` — success.
- Resources source `cc28c3226bb622c5a1edb4eed35adde0f31fd174`, CI `47558971006` — success.
- World Master source `080235b8d72d47e5aa5fdabe1ca93813c91908d7`, CI `47510768253`.
- Master SHA256 `ffa83a038b058fd7fa39014cd6b704fef2e2396d25b3854ad3786f0f7f29e1dd`.
- DX11 SHA256 `c61e027fd880bfe981520294890087301eef2fb1185a9c7ddcc8ba39c94775d9`.
- DX8 SHA256 `ae789349c082e83f2ef604a3c1b1771974ea1864dfe1806bc75e20e82e7d31fc`.
- Signed manifest `0ecebe3164ef918787eef0a9073432647e132bcdfb7b4acbe5af7a7c5466bcd1`.
- Player manifest216 файлов; размер всей игры около53.48GiB, обновление95→96 — около17MiB по сети.
- Server ZIP99 файлов, SHA256 `958dad37c2329c5a01a36568ab1f3bd2e80d8b3a1e214065dd708241d78e82bd`.
- Launcher binary **1.3.1**, сохранён прежний verified EXE.

Основные receipts:

```text
J:/LostZone_Work/_work/release_20261205_000096_reviewed
<Git root>/docs/audit/260_RELEASE96.md
<vault>/Evidence/Релизы/EV-REL-000096.md
<vault>/Evidence/Релизы/000096/
<vault>/Inbox/Сессии/2026-12-05_Выпуск96.md
```

Части проекта:

- **Клиентская мастер-копия:** `J:/LostZone/Lost Zone`.
- Лаунчер рядом: `J:/LostZone/LostZoneLauncher.exe`.
- **Standalone server:** `J:/LostZone_Work/Lost Zone Server`.
- **Архив хостеру:** `J:/LostZone_Work/Lost Zone Server.zip`.
- Combined server addon в мастер-копии: её `dedicated/`, `resources/server/`, server metadata/README; client root metadata остаётся client.
- **World Master:** `dedicated/LostZoneMaster.exe` внутри серверного комплекта/combined addon.
- **Public store:** `J:/LostZone_Work/publish`.
- **Distribution server:** `J:/LostZone_Work/Distribution Server/NetAnomalyServer.exe`.
- **Packer:** `J:/LostZone_Work/Packer/packer.exe`.

Публичный P2P адрес прежний:

```text
p2p://846f267bb56d69b8a2e85cfee11de5b938eb86538a607039571a536e14f85acd
```

Подтверждено реальным updater:95→96 без preseed новых файлов,144.2s,54.93MiB записанных/17.17MiB сетевых данных,6 изменённых файлов. Повтор0 network bytes. Проверены81–84,84 missing manifest, partial84, сохранение test appdata; updater реальной мастер-копии тоже подтвердил96. **Это не игровой тест и не доказательство, что удалённый ПК хостера обновлён.**

## 10. Код после96, включённый в97

На срезе source HEAD `ba79904ffbccab9c5fbc855a2cec9dafdf21f360`.

Новый native source: `135f72b8b0eba1b20ebf2f2aa13f8fed9e60065f`.

- Foundation `47572437586`: completed/success, все4 jobs.
- Full `47572440844`: completed/success, checks/shaders/engine, DX11 и DX8.
- Final resource source `ba79904ffbccab9c5fbc855a2cec9dafdf21f360`, resources-only `47572865628`: success.
- Между native135f и resource ba799 native `src` не менялся; последняя Lua правка усиливает owner/range admission.
- Новые artifacts скачаны и проверены в `<parent>/_backups/native_20261206_RP_final`: runtime/symbol/DX8 SHA/CRC, source/run/file manifest, EXE/PDB identity, client/server equality и archive-key identity прошли. Повторно сверить `native-reviewed.json` перед использованием.
- Новый DX11 SHA256 `b51fb316a92116f4ee722adc50c977fb4fb0d3f9c5cf27ee3bc1d6306d841c6e`; DX8 `4e064959e83b802136a29f1c3e176f2281534aa927eae7902e3a6288a92fbcf9`.
- Эти проверенные native outputs и final resources включены в опубликованную97;96 сохранена как предыдущая immutable поставка.

Новые изменения:

1. `6e4c16311`: реальная HF размерность — width/depth/height, то есть X/Z/Y. Исправлены перепутанные глубина/высота InventoryBox. Независимые реальные OGF bounds подтвердили прежнюю ошибку. В96 был убран square expansion, но оси ещё оставались перепутанными.
2. `7bb3ac4e9`: same-instance RP placement из native item menu, original HF preview, Alt+F move, F pickup; owner/grants/reach/LOS/surface/quest/ready checks, no create/release.
3. `14af3fb30`: durable UID в существующем CSE raw custom data, сохранение старой logic/cache, без новой SQLite/native snapshot schema.
4. `9ba3c8975`: сохранение полного RP item state в paired Lua checkpoint, server-only native restore, intent recovery до/после detach, offline state preservation.
5. `135f72b8b`: offline cache применяется только к тому же persisted UID, не к новому предмету с reused ID+section.
6. `ba79904ff`: живой nearby owner обязателен также для обходных/raw transfer путей.

Основные новые файлы:

```text
src/xrGame/netcoop_item_identity.h
src/xrGame/netcoop_prop_state.h
src/xrGame/netcoop_items.inc
src/xrGame/netcoop_events.inc
src/xrGame/InventoryBox.cpp
src/xrGame/ui/UIActorMenuInventory.cpp
src/xrGame/ui/UIMessages.h
src/xrGame/netcoop.h
src/xrGame/level_script.cpp
scripts/netcoop-overlay/server/netcoop_props.script
scripts/netcoop-overlay/client/netcoop_props_view.script
scripts/check-netcoop-props.py
scripts/check-native-props.py
scripts/check-native-item-identity.py
scripts/check-native-prop-state.py
```

Подробная память:

```text
<vault>/Inbox/Сессии/2026-12-06_РП_предметы_UID_и_коллизия.md
<parent>/_backups/owner_20261206_RP
<parent>/_backups/owner_20261205_B15/mesh-bounds.json
```

Не накладывать эти Lua на96 native: нужны новые exports и matched binary. Alt+F этой реализации доступен в97; в установленной96 его ещё не было.

Открытые P0 остаются открытыми: случайный kick/application silence, повторный вход/restore, уже missing original23651. Новый UID guard не является доказанной уникальной причиной старого кика и не воскрешает отсутствующий CSE объект. Телевизор/кассеты, точная radio phase/intermissions, карты/меню addons и другие карточки не объявлены завершёнными.

## 11. Начало нового выпуска: план и инвентаризация

Перед выпуском прочитать полный `Prompts/Выпуск_всего_проекта.md`, а не только этот файл.

1. Получить/проверить актуальное поручение на публикацию. Если оно уже есть — не переспрашивать. Старое историческое D05 и закончившаяся96 не заменяют актуальный scope.
2. Проверить Git HEAD/dirty/untracked и exact source всех ролей.
3. Прочитать signed `J:/LostZone_Work/publish/latest.json`: верхние поля `payload`/`signature`. Подпись проверяется public key из `launcher/app/brand.json`; сам payload JSON содержит version/manifest hash/size/files/launcher release.
4. Сверить фактические `runtime-layout.json`, `server-release.json`, EXE hashes и `.launcher/state/installed.json`. Номер в README не является доказательством версии.
5. Убедиться, что выбранные version/patch ещё не заняты. После завершённой97 вероятный следующий номер —98, но **перепроверить**, не использовать автоматически. Например `2026.12.06.2 /000098` — только после этой проверки.
6. Создать **новый staging**, не live install и не старую папку96.
7. Сохранить old latest/news/chunkstore/manifests, прежний server ZIP и заменяемые локальные файлы с hashes.
8. Проверить свободное место, процессы и доступ на замену EXE/DLL/ZIP. Не убивать текущую игру/World Master пользователя. Staging можно подготовить отдельно.

Секреты:

- Archive key file используется по существующему пути `J:/LostZone_Work/Compressor/private/lzpack-v1.key`.
- Packer signing key **path** читается из поля `signing_key` приватного `J:/LostZone_Work/Distribution Server/server_data/config.json`.
- Сам `config.json` может содержать пароли/identity. Не выводить весь файл и не переносить его в Markdown/Git/public ZIP.
- Public key из brand.json не секрет; private keys/seed/passwords — секреты. Не генерировать новую пару ключей или P2P identity ради исправления публикации.

## 12. Как использовать прошлые release helpers

Выполненный пример96:

```text
J:/LostZone_Work/_work/release_20261205_000096_reviewed/release96.py
```

Фазы: `prepare`, `pack`, `verify`, `deliver`, `publish`. Дополнительные helpers: `check_imports.py`, `launcher_matrix.py`, `launcher_p2p_full.py`, `master_update_state.py`, `final_delivery_check.py`, `confirm_publication.py`, `restart_distribution.ps1`, `record_release96.py` и `record_audit96.py`.

**Это выполненные одноразовые программы с hardcoded source/base/version/path/CI. Не запускать их повторно для97 и не менять просто все цифры96 на97.** Старый `release80.py` тем более не универсальная команда.

Для следующего выпуска создать новый reviewed tool/recipe, проверив:

- Новый `W` staging, новая version/patch, новый private ZIP/reconstruction directory.
- Реальный previous signed release и его staged client/server как baseline.
- Отдельные native source/run, resources source/run, Master source/run/hash.
- Новые cumulative resource bases от реально shipped96.
- Новые тексты news/README/update notes без обещания полного исправления открытых bugs.
- Актуальные process paths, новая matrix fixtures, actual installed versions.
- Отсутствие старого `patch_source/patch_notes/master_commit` в качестве ложного описания нового payload. Наследуемые исторические поля сверять/обновлять в новом candidate; уже подписанную96 задним числом не менять.
- Все `assert` previous version и immutable pointer checks остаются осмысленными, а не удаляются ради продолжения.

У stage/archive callbacks не все фазы идемпотентны. Если фаза упала после частичного выполнения — исследовать созданные файлы/receipts, не повторять всё blindly и не удалять рабочие папки целиком.

## 13. Ресурсный patch следующей версии

`scripts/make-release-patch.py` берёт **HEAD**, сравнивает overlay с переданными shipped bases и создаёт новый каталог. Исторический пример подготовки97 после96; для нового выпуска поменять номер и реально shipped базы:

```powershell
python scripts/make-release-patch.py `
  --version 000097 `
  --out 'J:/LostZone_Work/_work/NEW_RELEASE/patch' `
  --client-base cc28c3226bb622c5a1edb4eed35adde0f31fd174 `
  --server-base cc28c3226bb622c5a1edb4eed35adde0f31fd174
```

Этот пример **не является готовым полным релизом97**. Не запускать его, не выбрав реальную новую папку/version. Если HEAD содержит новые docs после accepted source, доказать отсутствие diff нужных `src`/overlay либо собирать из отдельного checkout принятого SHA. Не переименовывать artifact metadata под docs HEAD.

Для v2 configs пакуются в role archives, а не разбрасываются поверх установленных configs. Scripts/configs/assets идут в разные защищённые архивы. Проверить authentication, CRC, извлечение всех changed entries и равенство exact source bytes. Git blob LF и рабочий файл CRLF могут дать разные archive bytes: фиксировать, какой source действительно включён.

Наследовать полный проверенный baseline96. Сохранять нужные прежние packs/ресурсы: одной новой DB0 недостаточно для старых установок. Если клиенту84 не хватало81–83, доказательство решения — полный конечный manifest/bytes и updater matrix, а не просто номер latest.

## 14. Собрать полный client и clean server

Client stage должен содержать весь public baseline плюс новые matching `bin` DX11/DX8/DLL/notices и клиентские/shared resources. Серверные файлы/приватные данные туда не добавлять.

Server stage наследует clean canonical server baseline, получает matching native `dedicated`, server/shared resources, templates и правильный production Master. Не копировать в него всю игру или старый legacy `hoster`/Python layout.

Обновить и сверить:

- `runtime-layout.json`: role, release, patch, engine commit/CI, resources commit/CI, archives/path/size/hash, patch source/base.
- Server role metadata: **фактические** Master commit/CI/EXE hash/runtime kind.
- `server-release.json`: schema2, release/patch/date, compatible_client_release, latest client/server patch, source/CI всех ролей, Master hash, полная whitelist файлов.
- README/update instructions и реальные пользовательские news.

Если Master код не менялся — сохранить известный production Master и его собственный source/run/hash. Если менялся — доставить новый verified production artifact, проверить миграции/rollback. Не писать game source SHA в поле Master.

Проверка canonical server:

```powershell
python scripts/dist/make_standalone_server.py `
  --clean-runtime 'J:/LostZone_Work/_work/NEW_RELEASE/server' `
  --version 'NEW_VERSION' `
  --out 'J:/LostZone_Work/_work/NEW_RELEASE/standalone-verified'
```

Output должен быть новой папкой вне source. Builder проверяет required files, schema, список/size/hash, запрет приватного и server-role archive placement. Не обходить его проверки и не использовать `--legacy-layout` для нового выпуска.

ZIP хостеру собирать только из этого clean stage. Проверить точный список entries, каждый CRC/hash и отсутствие `appdata`, live SQLite/accounts, keys, host settings, logs/PDB/Compressor. `LostZoneMasterTest.exe` тоже не включать. Хостеру нужен цельный комплект с production Master/locations/resources/templates, а не только новая game EXE.

## 15. Hardlinks и экономия места

Immutable baseline files/старые packs допустимо hardlink-нуть **на том же томе** в staging. Между C и J hardlink может не работать; предусмотреть copy там, где это необходимо, и свободное место.

Любой файл, который будет меняться, писать в новый temporary file и заменять через atomic rename/`os.replace`. Не открывать shared inode для in-place write: иначе изменится и старый release/rollback/live file.

Так же действовать в updater fixtures: изменяемые старые файлы должны быть detached copies или реконструкциями подписанных bytes. Нельзя запускать repair над hardlinked изменяемым native/архивом и повредить live/stage.

На J уже был дефицит места. Есть подготовленные `J:/Clean_J_Safe.bat`, `J:/LostZone_J_Cleanup/Clean-J.ps1` и desktop «Очистить диск J.bat». Не считать любой `_work`/backup ненужным: release stages, signed baseline, rollback, symbols, protected source и junction targets могут быть необходимы. Перед очисткой перечень exact targets, отсутствие reparse/hardlink ловушек и возможность rollback. Никакого массового удаления «всего старого» ради упаковки.

## 16. Упаковать и проверить подпись/чанки

Прочитать actual `launcher/README.md`, `launcher/crates/packer/src/main.rs`, `lib.rs` и `launcher/crates/gamesync/src/{manifest,policy}.rs`.

Pack запускать в **private publish stage**, с унаследованными immutable packs/manifests/cache. Пример схемы:

```powershell
$publisherConfig = Get-Content -LiteralPath 'J:/LostZone_Work/Distribution Server/server_data/config.json' -Raw | ConvertFrom-Json
$env:RAYON_NUM_THREADS = '2'
& 'J:/LostZone_Work/Packer/packer.exe' pack `
  --input 'J:/LostZone_Work/_work/NEW_RELEASE/client' `
  --out 'J:/LostZone_Work/_work/NEW_RELEASE/publish' `
  --version 'NEW_VERSION' `
  --key $publisherConfig.signing_key `
  --product 'Lost Zone'
if ($LASTEXITCODE -ne 0) { throw 'Packing failed' }
```

В `--key` передаётся **путь к существующему private key file**, не содержимое ключа. Конфигурацию/переменные с секретами не печатать. Environment лучше ограничить дочерним process/восстановить после команды.

Если launcher код не менялся, сохранить прошлую verified launcher entry/version в signed latest. Иначе нужны собственный artifact и действительное повышение binary version; `packer launcher` — отдельная операция.

После pack:

1. Проверить Ed25519 подпись **ключом лаунчера**.
2. Проверить manifest BLAKE3/size/format/version/число файлов/общий размер.
3. Проверить unique/case-insensitive safe paths и отсутствие public server/private payload.
4. Проверить каждый chunk range/pack index/size, существование pack-файлов.
5. **Все новые/изменённые файлы реконструировать из итоговых chunks**, распаковать zstd где требуется, сверить chunk hash и exact staged bytes.
6. Сравнить с подписанными предыдущими manifests, включая старые80–84 и фактически установленный previous release.
7. Повторно сверить pairing native/resources, Master и role metadata.

Кэш размер+mtime допустим для доказанно неизменённых bytes. Не подделывать mtime/hash cache, чтобы «проверка прошла». Новый updater cache можно записать **после** завершённой signed byte verification, сохранив реальные mtime.

## 17. Проверить обновление старых версий до публикации

Для следующей версии повторить реальный updater matrix на изолированных папках:

- 81 → new.
- 82 → new.
- 83 → new.
- 84 → new.
- 84 с marker, но потерянным `.launcher/state/manifest.bin`.
- 84 с частично загруженным/потерянным архивом и `.nwpart`.
- Текущая previous version → new без подложенного нового payload.
- Повтор установленной версии:0 download.

Фикстуру строить из проверенного old signed manifest/chunks, а не назначать новой папке старый номер без соответствующих bytes. Добавить test appdata/unknown-file sentinel и проверить его сохранение.

Пример actual update engine против private file mirror:

```powershell
$brand = Get-Content -LiteralPath './launcher/app/brand.json' -Raw | ConvertFrom-Json
& 'J:/LostZone_Work/Packer/packer.exe' install `
  --url 'file:///J:/LostZone_Work/_work/NEW_RELEASE/publish' `
  --dir 'J:/LostZone_Work/_work/NEW_RELEASE/isolated-fixture' `
  --pubkey $brand.public_key --no-peers --hide-ip --connections 4
if ($LASTEXITCODE -ne 0) { throw 'Updater verification failed' }
```

Проверить установленный version/manifest hash, все changed bytes, полный итоговый manifest и пользовательские файлы. Не засчитывать local preseed как сетевую загрузку. На96 реальные81–84 скачивали существенно больше, чем95→96: старые installs требуют промежуточного функционального payload.

Исторические fixture папки могут называться `85`/`84-partial`, но внутри уже стоять96. Перед новым тестом читать actual installed marker, а не ориентироваться на имя каталога. У96 актуальный real P2P test был95→96.

## 18. Доставить master-copy, standalone и ZIP

Пока пользователь не поручил выпуск, можно подготовить reviewed bundle/receipt/rollback и сообщить готовность. Когда выпуск поручен — довести поставку, не ограничиваться новым `latest.json`.

Перед live заменой:

```powershell
Get-CimInstance Win32_Process |
  Where-Object { $_.Name -match 'LostZone|NetAnomaly' } |
  Select-Object ProcessId,ParentProcessId,Name,ExecutablePath
```

Не показывать CommandLine неизвестных процессов: там могут быть private arguments. Для контроля собственной службы проверять только необходимые paths/parent/флаги. Проверить image write/replace locks без записи bytes. Не завершать игру/Master владельца по догадке.

Доставка whitelist → temporary file → hash check → backup previous → atomic replace → final hash.

Проверить каждый комплект:

1. `J:/LostZone/Lost Zone`: client bin/resources/README и client `runtime-layout.json`.
2. `J:/LostZone_Work/Lost Zone Server`: полный canonical server, production Master и server `runtime-layout.json`.
3. Combined addon в мастер-копии: dedicated + server-role resources + server metadata; **не server runtime-layout поверх client**.
4. `J:/LostZone_Work/Lost Zone Server.zip`: новый verified archive; previous ZIP сохранить.
5. Launcher binary — прежний verified либо собственный новый artifact; игровое обновление не обязательно меняет EXE лаунчера.

`launcher --master` сам не обновляет всю мастер-копию: она доставляется явно и затем проверяется обычным signed updater. Appdata, пользовательский `fsgame`, приватные конфиги и настройки не переносятся из clean stage и не сбрасываются.

На Windows держать открытый DELETE-access handle ZIP во время `os.replace` может самому мешать замене. Проверочный handle закрыть **до** atomic replacement. Если lock возник позже — остановиться на конкретном файле, сохранить staged archive/rollback и выяснить владельца handle; не удалять старый ZIP первым.

## 19. Опубликовать payload и затем latest

Порядок promotion:

1. Неизменяемые новые packs.
2. Manifests и при необходимости launcher payload.
3. Проверенный chunkstore/cache и news.
4. **`latest.json` atomic последним.**

Перед promotion проверить, что live previous latest не изменился после начала staging. Для существующего immutable файла в public store требовать совпадение hash/bytes, не перезаписывать под тем же именем другой контент.

Не менять key/node identity. Не обозначать старую EXE новым source. Не писать в news «всё исправлено», если game PASS отсутствует. Если после promotion есть проблема — фиксировать её и выполнять согласованный rollback matching набора, а не тихо менять bytes уже signed версии.

## 20. Перезапуск раздачи и сетевое доказательство

Distribution не равен World Master. Реальная служба:

```text
J:/LostZone_Work/Distribution Server/NetAnomalyServer.exe
J:/LostZone_Work/Distribution Server/Start Distribution Server.ps1
http://127.0.0.1:8787/
```

Перед restart определить PID по listener8787 и проверить exact EXE path. Родителя завершать только если доказано, что это собственный helper с нужным script path. Не использовать старые PID из отчёта: они переиспользуются.

Stock helper запускать скрыто, без браузера. Шаблон PowerShell:

```powershell
$helper = 'J:/LostZone_Work/Distribution Server/Start Distribution Server.ps1'
Start-Process powershell.exe `
  -ArgumentList @('-NoProfile','-ExecutionPolicy','Bypass','-File',('"'+$helper+'"'),'-NoBrowser') `
  -WorkingDirectory 'J:/LostZone_Work/Distribution Server' `
  -WindowStyle Hidden
```

Это **запуск**, не универсальная команда рестарта: если старая раздача уже работает, helper обнаружит её и не перечитает новый chunkstore. До запуска штатно/точечно остановить только доказанный distribution process либо проверить поддерживаемый reload. Сохранить прежние `server_data`, config и node seed; не генерировать новый identity.

У владельца была особенность Happ TUN: direct iroh DNS иногда не работал, тогда уже существующий loopback CONNECT `127.0.0.1:10809` помогал. Stock helper применяет fallback только к своему child и только при listener и отсутствии заданных HTTP_PROXY/HTTPS_PROXY. Не менять системный proxy/VPN/firewall/AV/pagefile ради предположения. Логи могут содержать чувствительные URLs — в публичный отчёт переносить только необходимое.

Проверить:

- Панель200.
- В логе **прежний** public P2P address и relay connected.
- Получение именно нового signed latest и manifest **реальным P2P updater**.
- Полное previous→new без новых preseed files.
- Повтор:0 network bytes.
- Actual updater master-copy подтверждает new installed marker и client role.

Пример проверки на fixture:

```powershell
$brand = Get-Content -LiteralPath './launcher/app/brand.json' -Raw | ConvertFrom-Json
& 'J:/LostZone_Work/Packer/packer.exe' install `
  --url $brand.base_urls[0] `
  --dir 'J:/LostZone_Work/_work/NEW_RELEASE/p2p-fixture' `
  --pubkey $brand.public_key --no-peers --hide-ip --connections 4
```

Просто наличие нового локального latest, открытая панель или строка «relay connected» ещё не доказывает доступность полного обновления.

## 21. Финальные receipts и сообщение владельцу

В receipts сохранить:

- version/patch, previous/new manifests/signature verification.
- Native/resources/Master/launcher source и exact CI каждого.
- EXE/DLL/archive hashes, CRC, PDB identity отдельно.
- Canonical server file list и named ZIP hash.
- Что реально установлено, что опубликовано, что только candidate.
- Compatibility matrix/partial/missing-manifest и actual P2P summary/repeat.
- Сохранение пользовательских данных и rollback paths.
- Game acceptance false/true по фактам; hoster receipt отдельно.

Записать новый `docs/audit/`, Obsidian session/evidence, обновить existing Task/Stage/Dashboard/оперативную память, прогнать vault tools и проверить личные галочки.

Владельцу коротко: номер, какие комплекты обновлены, ссылка на серверный ZIP, что обе стороны должны совпадать, что перезапустить, какие существенные bugs ещё не закрыты. Не говорить «можно заходить на сервер хостера», если его обновление не подтверждено. Локальная замена ZIP не обновляет удалённый ПК сама.

## 22. Откат

Сохранять предыдущие payload/manifests/ZIP и replaced files. Rollback должен вернуть **согласованную пару** native/resources/metadata и при необходимости Master/launcher, затем соответствующий signed pointer и reload distribution.

Не откатывать живую SQLite/мир к старому checkpoint вместе с клиентскими файлами по умолчанию. Это другая операция и может потерять новые данные. Не удалять новые immutable public packs, если они уже у игроков: старые manifests должны оставаться восстанавливаемыми.

До rollback проверить совместимость сохранений/миграций на конкретном source. Отсутствие изменения SQL/native file schema в новом UID коде не заменяет реальный тест downgrade всего проекта.

## 23. Частые ошибки, уже встречавшиеся в проекте

- Запуск Git из родительского каталога и вывод «репозиторий пропал».
- Push в `origin` вместо нужного remote.
- Старый README/прошлый процент принят за актуальную приёмку.
- Native tests локально или `GITHUB_ACTIONS=true` для обхода guard.
- Только client overlay обновлён, server/native/Master остались старыми.
- Master заменён game EXE или fixture EXE.
- Server metadata перезаписала client role в combined install.
- Новый root server patch перекрыт старым `resources/server` mount.
- Номер latest изменён без полного payload/старых cumulative ресурсов.
- Подписанный pack не восстановлен из chunks против staged bytes.
- Локальный preseed засчитан как полная публичная загрузка.
- Cache/mtime подделаны, а byte verification не выполнялась.
- Приватные ключи/live accounts/logs/PDB попали в public package.
- Hardlinked файл изменён in-place и испортил baseline/rollback.
- Фикс чужих предметов сделан только на клиенте и создал дюп.
- Уникальный UID после restart подменён совпадением ID+section.
- Timeout увеличен вместо устранения причины; отсутствующий предмет просто проигнорирован.
- Аддон скопирован как SP код без authority/persistence/observer адаптации.
- Выход/сон из старого сообщения воспринят как разрешение выключить ПК сейчас.
- Из галочек/скриншота/зелёного CI автоматически выведен полный game PASS.

## 24. Конкретный следующий шаг для Gemini

1. Прочитать перечисленные правила/vault и этот snapshot; проверить actual HEAD/status/latest.
2. Сверить новые native artifacts в `_backups/native_20261206_RP_final` с `native-reviewed.json` и указанными final hashes/PDB/metadata. CI IDs выше уже завершились success.
3. Читать финальное дополнение последней памяти сессии: временные записи «CI выполняется» относятся к прежнему checkpoint, а не отменяют final results. Историю failed/superseded runs сохранить.
4. RP/UID/collision candidate уже поставлен97. Для следующего изменения брать актуальную97 как baseline, готовить новый reviewed matching candidate и соблюдать актуальный scope владельца.
5. Игровая приёмка: размещение еды/медикамента/оружия, точный UID/uses/condition/mixed ammo/addons/box count/contents; owner/granted/other player/NPC; move/pickup; restart до/после detach; reconnect/cross-map; реальные collision витрин/стеллажей и поворот модели. Тестировать на одной зафиксированной build-паре.
6. По P0 кика/смерти использовать новые build-pinned логи, когда они появятся. Старые16:26 не выдавать за тест96/нового кандидата.
7. После этого продолжать следующие карточки из базы. Телевизор/кассеты пока только исследованы: OGF имеет screen material `fx\fx_stalker`, найден каталог существующих видео, но полноценного MP TV-плеера/редких кассет ещё нет.

Работать автономно, сохранять проверяемую память, исправлять причины и не объявлять завершённым то, что проверялось только через doubles.

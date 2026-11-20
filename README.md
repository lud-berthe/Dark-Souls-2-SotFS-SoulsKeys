# SoulKeys

SoulKeys ajoute des raccourcis clavier pour les sorts mémorisés et les objets rapides dans **Dark Souls II: Scholar of the First Sin** sur Windows x64.

## Installation

Choisis l’archive correspondant au chargeur déjà installé. Les noms ci-dessous correspondent à la version 1.0.0. Les ZIP sont à télécharger depuis [Releases](../../releases) ou à générer avec les commandes de compilation.

| Chargeur | Archive | Module installé |
| --- | --- | --- |
| Lazy Loader | `SoulKeys-1.0.0-lazy-loader.zip` | `dllMods/SoulKeys.dll` |
| ASI Loader x64 | `SoulKeys-1.0.0-asi-loader.zip` | `scripts/SoulKeys.asi` |

Jeu fermé, extrais une seule archive dans le dossier `Game`, à côté de `DarkSoulsII.exe`. Chaque archive contient le module, son fichier `SoulKeys.ini` et sa licence. Le chargeur s’installe séparément.

- **Mise à jour** – remplace le module et conserve ton `SoulKeys.ini`.
- **Migration depuis Item and Spell Hotkeys** – retire `ItemSpellHotkeysSotFS.dll` ou `ItemSpellHotkeysSotFS.asi` et renomme ton ancien INI en `SoulKeys.ini` pour conserver tes réglages.
- **Désinstallation** – retire les fichiers `SoulKeys.*` du dossier `dllMods` ou `scripts`.

## Raccourcis

| Touches par défaut | Sélection |
| --- | --- |
| Rangée du haut `1 2 3 4 5 6 7 8 9 0` | Sorts distincts, dans leur ordre de mémorisation. Les doublons et les emplacements vides sont sautés. |
| Pavé numérique `1 2 3 4 5 6 7 8 9 0` | Cases d’objets 1 à 10. Une case vide est ignorée et garde son numéro. |

Les chiffres utilisent leurs positions physiques, y compris sur AZERTY. L’état de Verr Num et de Verr Maj ne change pas les raccourcis. Les touches personnalisées par lettre suivent la disposition active.

- Un appui sélectionne. Un deuxième appui sur la même touche dans les **280 ms** utilise le choix. Pour les actions qui le permettent, maintiens le second appui pour prolonger l’usage.
- Pour lancer un sort, SoulKeys utilise si possible l’outil compatible déjà actif. Si un changement est nécessaire, le jeu l’anime, puis rétablit l’arme et la prise d’origine à la fin de la série.
- Pendant une action, le dernier choix en attente s’affiche dans le HUD. Le jeu l’applique après sa récupération. La commande normale d’objet ou d’incantation peut aussi confirmer ce choix. Une incantation confirmée ainsi conserve la main et le geste utilisés.
- Un changement manuel d’arme ou de prise prend la priorité. Les raccourcis s’ajoutent aux affectations existantes du jeu.

## Configuration

Modifie `SoulKeys.ini` à côté du module, puis relance le jeu. Les sections `[NumberRow]` et `[Numpad]` se règlent indépendamment.

| Réglage | Défaut | Effet |
| --- | --- | --- |
| `Enabled` | `true` | Active SoulKeys. |
| `DoubleTapWindowMs` | `280` | Délai du double appui, en millisecondes. `0` désactive l’usage au double appui. |
| `Target` | `spells` / `items` | Choisit les sorts, les objets ou désactive le groupe avec `off`. |
| `UseOnSinglePress` | `false` | Utilise le choix dès le premier appui. Pour prolonger l’action, maintiens ce même appui. |
| `RestorePreviousSelection` | `true` | Rétablit la sélection d’avant le premier appui d’un usage ou d’une série. Un changement manuel de sélection prend la priorité pour le type concerné. |

Le choix de la main, les délais, le décalage des cases et les touches personnalisées sont décrits dans les [réglages avancés](docs/advanced-settings.ini). Les erreurs de configuration et de compatibilité sont consignées dans `SoulKeys.log`.

## Compilation

Il faut Windows x64, MSVC avec les outils C++ x64 et le SDK Windows, CMake 3.21 ou plus récent, et PowerShell 7 pour générer les ZIP.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
pwsh -File tools/package-release.ps1
```

Les modules sont générés dans `build/Release/` et les ZIP dans `dist/`. Pour tester aussi les signatures sur une copie locale de `DarkSoulsII.exe`, voir [Validation](docs/validation.md). Les [notes d’intégration](docs/native-layout.md) décrivent les points d’entrée et les structures utilisés.

Les essais en partie documentés concernent Lazy Loader. Le chargement ASI est couvert par les tests automatisés. Le comportement en jeu avec ASI, la mise à jour clavier et la compatibilité réseau restent à vérifier.

## Licence et crédits

SoulKeys est distribué sous licence MIT. Les notices de MinHook et de son désassembleur HDE sont incluses dans la [licence distribuée](LICENSE.txt). Les sources de [MinHook](https://github.com/TsudaKageyu/minhook) sont fournies avec leur [licence](third_party/minhook/LICENSE.txt).

Les travaux de [DS2S META](https://github.com/pseudostripy/DS2S-META) et de la [table DS2 SotFS de Boblord](https://github.com/boblord14/Dark-Souls-2-SotFS-CT-Bob-Edition) ont servi de références pour l’analyse.

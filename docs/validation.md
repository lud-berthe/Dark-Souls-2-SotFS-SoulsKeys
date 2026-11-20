# Validation

## Tests automatisés

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

| Test CTest | Couverture |
| --- | --- |
| `behavior` | Configuration, raccourcis physiques, dispositions AZERTY/QWERTY, double appui et maintien, sélection, demande en attente, changements d’arme et restauration. |
| `native_adapter` | Mémoire simulée du jeu, clavier, inventaire, équipement, commandes et aperçu HUD. Vérifie notamment la synchronisation de la sélection, les annulations et les interventions manuelles. |
| `signatures` | Rejet d’une image vide par défaut. Avec `GAME_EXE`, vérifie la résolution sur l’image du jeu, y compris quand elle est relocalisée, ainsi que le rejet des correspondances ambiguës. |
| `loader_dll` et `loader_asi` | Chargement du module, export `InitializeASI`, appels d’initialisation répétés et refus d’un hôte dépourvu des signatures du jeu. |

Pour exécuter le contrôle complet des signatures, indique le chemin d’une installation locale. Le test ouvre l’exécutable comme un fichier de données.

```powershell
cmake -S . -B build -A x64 "-DGAME_EXE=C:/chemin/Game/DarkSoulsII.exe"
ctest --test-dir build -C Release -R '^signatures$' --output-on-failure
```

## Vérification en partie

Les essais avec Lazy Loader ont confirmé la sélection et l’usage des objets, l’enchaînement Estus puis pierre de soin, l’aperçu du choix en attente, l’incantation et la restauration animée de l’arme et de sa prise. La commande normale a également été essayée avec un objet et un sort affichés en attente. La compatibilité complète avec Dedicated Actions, Seamless Co-op et les sessions réseau reste à vérifier.

| Scénario à reproduire | Résultat attendu |
| --- | --- |
| Rangée du haut et pavé numérique sur AZERTY/QWERTY avec Verr Num et Verr Maj | Appui, double appui et maintien répondent aux mêmes positions. Les flèches et les touches de navigation restent distinctes. |
| Objet ou sort à charge ou à canalisation | Relâcher la touche relâche la commande. Le choix suivant attend la récupération native. Le maintien des objets reste à confirmer en jeu. |
| Outil compatible dans une autre case ou dans l’autre main, arme initialement tenue à deux mains | Changement animé, incantation, puis restauration de l’arme et de la prise initiales. |
| Sélection vide ou sort sans charge, perte de contrôle, mort ou changement de personnage | Une sélection invalide laisse agir la commande normale ou le choix valide déjà en attente. Une transaction devenue invalide est annulée. |
| `UseOnSinglePress` et `RestorePreviousSelection` dans les deux groupes | Chaque groupe applique sa propre règle. Une sélection manuelle prend la priorité pour le type concerné. |
| Installation ASI | Vérifier le chargement et reproduire les scénarios ci-dessus dans le jeu. |

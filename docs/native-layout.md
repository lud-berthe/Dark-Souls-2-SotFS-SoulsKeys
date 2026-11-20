# Notes d’intégration native

Références constatées dans l’exécutable local. Les RVA servent de repères d’analyse et ne sont pas utilisées comme adresses dans le mod.

| Fonction / donnée | RVA observée | Utilisation |
| --- | --- | --- |
| ChrPadManipulator::Update | `0x367750` | Propriétaire `+0x10`, vue de commandes `+0x20` ; référence RIP au manager local |
| Traduction de commandes | `0x364e40` | Après la traduction vanilla, avant les consommateurs de combat |
| Sélection de configuration d’équipement | `0x347c70` | Copie style `+0x10`, cases `+0x14/+0x18`, conserve les deux identifiants de munitions, copie la case de sort actif `+0x508`, marque les rafraîchissements |
| Sélecteur d’action de combat | `0x396680` | Renvoie un numéro de commande (par exemple `1` / `3`) ; ce résultat ne détermine pas si le geste est magique |
| Position de l’arme | `0x397a80` | Variante native de prise par main, utilisée pour retrouver le geste |
| Recherche du geste d’arme | `0x397510` | Appel retrouvé dans `0x395b40` ; retourne WeaponAttackMotionParam. Son champ `+4` identifie les types magiques 8 à 12. |
| Cache ItemParam | `0x1bb0f0` | Objet d’inventaire vers ItemParam ; référence SpellParam à `ItemParam+0x24` (`+0x18` référence ArmorParam) |
| Recherche SpellParam | `0x359030` | Table chargée `params+0x540` ; aucun tableau d’identifiants d’objets figé. `params+0x4a0` est une autre table et ne convient pas. |
| Rafraîchissement du sort actif | `0x1b3b10` | Met à jour le handle `inventory+0x259ea` et le cache après la sélection de l’index. Appel, sans interception supplémentaire. |
| Disponibilité native | `0x38e850` | Même prédicat que le manipulateur vanilla |
| Sélecteurs d’objets et sorts | `0x1b3c60/0x1b3c90` | Établissent les offsets d’index `0x259ee/0x259ef` |
| Application d’arme par l’événement d’animation | `0x36b9d0` | Contexte `+0x20` = personnage, arguments main/case/indicateur natif. Appelle le sélecteur `0x349d30` puis la synchronisation du personnage. Seule la case d’une demande locale en attente est substituée. |
| Cycle de sort | `0x1b2870` | Cache persistant `inventory+0x25990`, octet `+0xf001` ; coalesce certains sorts identiques, donc pas utilisé pour sélectionner une case exacte |

Chaîne locale : manager obtenu par le code RIP ; joueur `manager->+0x50->+0x10`. Inventaire de sac `manager->+0xa8->+0x10->+0x10->+0x10`. Le manipulateur actif doit avoir ce même joueur comme propriétaire. L’inventaire expose ses listes natives via la méthode virtuelle `+0x48` : catégorie 4 objets rapides, catégorie 5 sorts.

Équipement : `player->+0x378->+0x28`. Six entrées, groupées par main, à partir de `+0x50`, pas de `0x48`. Chaque entrée contient l’identifiant, WeaponParam `+8`, WeaponActionCategoryParam `+0x10`, WeaponTypeParam `+0x18`. Capacités dans WeaponTypeParam : sorcellerie `+0`, miracle `+1`, pyromancie `+2`, maléfice de bâton `+3`, maléfice de cloche `+0x53`. Les données chargées des mods sont donc consultées aussi.


## Entrées clavier et commandes

Les raccourcis numériques utilisent les indices physiques DirectInput lus dans le cache des claviers actifs du jeu. Pour les lettres configurées, `MapVirtualKeyEx` convertit la touche selon la disposition active. Le pavé numérique et les touches de navigation ont des indices distincts. Les modificateurs génériques acceptent leurs variantes gauche et droite.

La vue de commandes expose les fronts de pression, de maintien et de relâchement à `+0x128`, `+0x12c` et `+0x130`. Les bits 0 à 3 correspondent aux attaques légères puis fortes, droite puis gauche pour chaque paire. L’usage d’objet est au bit 7 et les changements d’arme aux bits 10 et 11. Une confirmation manuelle conserve la commande d’incantation exacte et vérifie qu’elle produit encore un geste magique.

## Sélection, usage et restauration

La sélection d’un sort synchronise l’inventaire et l’équipement. Les positions de raccourcis regroupent les entrées par identité SpellParam et privilégient une copie chargée. Une ligne d’équipement équivalente peut servir d’alias quand celle de la copie d’inventaire est vide.

Le passage temporaire vers un outil et le retour passent par l’événement natif de changement d’arme. La substitution de la case est appliquée une fois pour le personnage et la main attendus. Quand la dernière arme de retour s’applique, le setter natif peut rétablir la prise à deux mains dans le même événement. Les styles 2/3 appartiennent à la main droite et 5/6 à la gauche. Les verrous d’action restent sous le contrôle du jeu.

Le moteur conserve une seule sélection ou utilisation à venir. La permission native des objets dépend aussi du bit 12 à `status+0x4c8` et du compteur à `status+0x598`. Quand un usage change la sélection d’objet, le jeu reçoit la nouvelle sélection lors d’une mise à jour avant de recevoir la commande d’usage. L’usage maintenu conserve l’identité de l’appui d’origine. La perte du joueur local ou de son manipulateur invalide la transaction.

## Aperçu du HUD

L’adaptateur expose le choix en attente aux lecteurs du panneau d’équipement pour le joueur local. Il substitue la description d’objet sur l’appel du panneau et passe une copie de l’équipement au lecteur de sort. Les compteurs utilisent les données du jeu. La sélection utilisée par le combat change lors de l’exécution de la demande.

## Résolution des signatures

SoulKeys résout les fonctions par signatures au chargement. Une signature obligatoire absente ou ambiguë désactive le module et laisse un diagnostic dans `SoulKeys.log`. Certaines signatures reconnaissent le corps d’une fonction après son entrée pour prendre en compte une interception préalable. Le test `signatures` exerce la résolution avec une image locale du jeu.

- [État immédiat du clavier dans DirectInput](https://learn.microsoft.com/en-us/previous-versions/windows/desktop/ee418261(v=vs.85))
- [Codes physiques DirectInput](https://learn.microsoft.com/en-us/previous-versions/windows/desktop/ee418641(v=vs.85))

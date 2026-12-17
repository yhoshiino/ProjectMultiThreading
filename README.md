# Particules SFML : optimisation multithread en C++

Simulation de particules (sable et glu) avec collisions et cohésion. Le code de base, **mono-thread**, était fourni par notre professeur (simulation, profiler, HUD, défi). Notre travail a consisté à l’optimiser.

## Résultats

Bench sans fenêtre, 60 000 particules, en Release. Temps moyens par frame.

| Threads | Avant | Après | Gain |
|---:|---:|---:|---:|
| 1 | 112,99 ms | 66,93 ms | × 1,69 |
| 2 | 103,36 ms | 38,22 ms | × 2,70 |
| 4 | 116,14 ms | 22,84 ms | × 5,08 |
| 8 | 117,96 ms | **17,46 ms** | **× 6,76** |

De la version de départ (1 thread) à la version finale (8 threads) : **112,99 ms → 17,46 ms, soit × 6,47**.

### Accélération selon le nombre de threads (version finale)

| Threads | Accélération | Efficacité |
|---:|---:|---:|
| 1 | × 1,00 | 100 % |
| 2 | × 1,75 | 88 % |
| 4 | × 2,93 | 73 % |
| 8 | × 3,83 | 48 % |

Avant optimisation, ajouter des threads n’apportait rien (× 0,96 à × 1,09).

### Détail par étape à 8 threads

| Étape | Avant | Après | Gain |
|---|---:|---:|---:|
| Collisions | 64,26 ms | 6,93 ms | × 9,3 |
| Cohésion | 31,81 ms | 4,40 ms | × 7,2 |
| Intégration | 14,23 ms | 2,12 ms | × 6,7 |
| Grille | 3,75 ms | 2,67 ms | × 1,4 |
| Sommets | 1,54 ms | 0,67 ms | × 2,3 |
| Tri (nouvelle étape) | – | 0,77 ms | – |

À 1 thread, la grille est plus lente qu’avant (3,72 → 7,41 ms) : sa version parallèle ajoute des compteurs atomiques et un tri par case. Ce coût est compensé dès 4 threads.

## Ce que nous avons changé

- **Intégration** : découpée en lots de taille fixe, avec un générateur aléatoire local à chaque lot.
- **Grille** : construite en parallèle (compteurs atomiques, somme cumulée, rangement, tri par case).
- **Collisions et cohésion** : la grille est parcourue par lignes, en plusieurs passes, sans verrou.
- **Mémoire** : les particules sont triées par case une fois par frame pour mieux utiliser le cache.
- **Statistiques** : un compteur par ligne, fusionné ensuite.
- **Rendu** : sommets préparés en parallèle, cache de couleurs supprimé. L’affichage reste sur le thread principal.

## Déterminisme

La version multi donne exactement le même résultat que la version mono : lots de taille fixe, ordre des passes constant et cases triées. Le test compare une empreinte des particules à chaque frame.

## Utilisation

Compiler en **Release**, puis lancer le programme pour ouvrir le menu, ou utiliser un argument :

| Argument | Action |
|---|---|
| `--test` | Vérifie que mono et multi sont identiques |
| `--bench` | Mesure 1, 2, 4 et 8 threads (`bench_particules.csv`) |
| `--capture` | Prend une capture d’écran puis ferme |

### Commandes

| Touche | Action |
|---|---|
| M | Mono / multi |
| Haut / Bas | Nombre de threads |
| C | Défi 60 FPS |
| T | Enregistrer une trace |
| R | Réinitialiser |
| Espace | Pause |
| F12 | Capture |
| Clic gauche / droit | Attirer / repousser |

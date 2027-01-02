# Dans vm.sh : les images partagees entre instances. Le dossier des .exe contient dlls.exe et ses DLL (construire.sh).
sale() { T=0; for p in $(pidof passerelle passerelle32); do v=$(awk '/^Private_Dirty/{print $2}' /proc/$p/smaps_rollup 2>/dev/null); T=$((T+${v:-0})); done; echo $T; }
dix() { for i in 1 2 3 4 5 6 7 8 9 10; do sleep 30 | passerelle dlls.exe attends > /tmp/o$i 2>&1 & [ $i != 1 ] || sleep 2; done; sleep 8; }
dit() { if [ "$1" = 0 ]; then echo "ok   $2"; else echo "RATE $2"; fi; }
cp dll0.dll inutile.dll # une DLL que personne ne demande : pas d'image pour elle
passerelle dlls.exe > /tmp/seul; [ $? = 0 ] && grep -q salut /tmp/seul; dit $? "une instance"
[ -z "$(ls /run/passerelle-images 2>/dev/null)" ]; dit $? "une instance ne laisse rien"
dix; [ $(cat /tmp/o* | grep -c pret) = 10 ]; dit $? "dix instances repondent"
RES=$(cat /tmp/o* | grep salut | sort | uniq -c | tr -s ' ')
AVEC=$(sale); IMG=$(du -sk /run/passerelle-images | cut -f1); N=$(ls /run/passerelle-images | grep -vc '\.vu'); [ $N = 9 ]; dit $? "une image par fichier utilise ($N)"
ls -ln /run/passerelle-images | grep -v '\.vu' | grep -q '^-r--------.* 0 *0 '; dit $? "images a root, illisibles des programmes"
grep -q passerelle-images /proc/$(pidof passerelle passerelle32 | cut -d' ' -f1)/maps 2>/dev/null; F=0; for p in $(pidof passerelle passerelle32); do ls -l /proc/$p/fd 2>/dev/null | grep -q 'passerelle-images' && [ "$(awk '/^Uid/{print $2}' /proc/$p/status)" != 0 ] && F=1; done; dit $F "aucun descripteur d'image dans un programme"
wait; [ -z "$(ls /run/passerelle-images)" ]; dit $? "images effacees a la fin"
export PASSERELLE_SANS_IMAGES=1; dix; SANS=$(sale); REF=$(cat /tmp/o* | grep salut | sort | uniq -c | tr -s ' '); wait
[ -n "$RES" ] && [ "$RES" = "$REF" ] && [ $(echo "$RES" | wc -l) = 1 ]; dit $? "meme resultat avec et sans images, DLL relogees comprises ($RES )"
echo "memoire propre des dix instances : $AVEC Kio avec images (plus $IMG Kio d'images, comptees une fois), $SANS Kio sans"
[ $AVEC -lt $((SANS * 2 / 3)) ]; dit $? "les images font economiser au moins un tiers"

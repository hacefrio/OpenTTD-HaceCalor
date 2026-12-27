OPENTTD UNDERGROUND SERVER FOR LINUX
====================================

This holds the game as a server (without windows), a web page to manage it (the "backoffice") and an
installer.


WHAT YOU NEED
- A VPS with 64-bit Ubuntu 24.04 (x86-64). For a map of 2048 x 2048 with players and without computer
  rivals: 2 cores, 4 GB of memory and 40 GB of disk. The speed of a core matters, not how many there are.
- Everybody has to play with the Windows package of the same version as this server. The server
  refuses other versions.
- Optional: a domain or subdomain that points to the address of the VPS, to open the page with HTTPS.


INSTALLING
1. On your computer, copy the file to the VPS (use the user and address your provider gave you):

     scp openttd-server-linux.tar.gz USER@VPS.ADDRESS:

2. Log in to the VPS:

     ssh USER@VPS.ADDRESS

3. Unpack and install:

     tar xzf openttd-server-linux.tar.gz
     cd openttd-server
     sudo ./install.sh

   It asks for the name of the server, the password to join, the size of the map, the user and
   password of the page (10 characters or more) and the domain.

   The first time it makes the map, which takes a couple of minutes for the big sizes, and nobody can
   join until it is ready.


PLAYING
In the game: Multiplayer > Add server > VPS.ADDRESS:3979, and then the password.
The server is not in the public list of OpenTTD. It pauses by itself when nobody is connected.


THE PAGE (BACKOFFICE)
- With a domain: https://YOUR.DOMAIN
- Without a domain, keep this running on your computer
     ssh -L 8080:127.0.0.1:8080 USER@VPS.ADDRESS
  and open http://127.0.0.1:8080 in the browser. The page can not be seen from the internet.

Sections:
- Summary: state, game date, players, companies and server load. When the load gets to 100%, the VPS
  can not keep up the speed of the game any more.
- Statistics: charts of every company, the lines that earn most and the biggest towns.
- Timelapse: a picture of the map for every month in the game, with buttons to play it and to make a
  video. Of the oldest ones, one picture a year is kept.
- Mod options: they can only be changed here. Players see them, but locked.
  The maximum of companies (up to 100) and of players is here too.
- Manage: pause, save, send messages, kick or ban players, go back to a savegame and start a new game.

A year in the game takes 12 real minutes, so a whole day with somebody connected is about 100 years.
To make it last, choose longer years in "Mod options" before you start in earnest.


WHEN THE VPS DOES OTHER THINGS TOO
The game uses almost a whole core, port 3979 (outside) and 8080 (inside only). The installer leaves
your other programs alone. When you already have a web server, add the site to it. For nginx:
     location / {
       proxy_pass http://127.0.0.1:8080;
       proxy_set_header X-Forwarded-For $remote_addr;
       proxy_set_header X-Forwarded-Proto $scheme;
     }
When another program uses port 8080, change the number in
/etc/systemd/system/openttd-backoffice.service and run sudo systemctl daemon-reload.


UPDATING
Copy the new package and repeat step 3. The game, the settings and the history are kept.
Players have to update their game at the same time.


USEFUL COMMANDS
  sudo systemctl status openttd            see whether it runs
  sudo journalctl -u openttd -f            see the messages of the game
  sudo systemctl restart openttd           restart (it saves first and goes on with the same game)
  sudo systemctl restart openttd-backoffice
Change the password of the page, or add somebody:
  sudo -u openttd python3 /opt/openttd/backoffice/backoffice.py --game /var/lib/openttd --set-user NAME


WHERE EVERYTHING IS
  /opt/openttd                    the program
  /var/lib/openttd                savegames (save), settings (openttd.cfg) and passwords (secrets.cfg)
  /var/lib/openttd/backoffice     history, pictures and video
A copy of /var/lib/openttd is a backup of everything.
To change settings, stop the game (sudo systemctl stop openttd), edit openttd.cfg and start it again.


SECURITY
- When the firewall (ufw) is on, the installer opens port 3979 of the game and, when you gave a
  domain, ports 80 and 443. When it is off, it stays off. To use it on a VPS with nothing else:
     sudo ufw allow OpenSSH && sudo ufw allow 3979 && sudo ufw allow 80,443/tcp && sudo ufw enable
- The page locks out for 15 minutes whoever gets the password wrong 6 times. Use a password that you
  do not use anywhere else.
- Log in to the VPS with an SSH key instead of a password, when your provider allows it.

# Bienvenida a Latam Smash Club

Mensaje para mandar **por privado** a una persona nueva. Antes, el admin le crea su usuario
(ver "Para el admin" abajo).

---

¡Hola! Ya tienes acceso al club. Esto es solo para ti, **no lo compartas**:

- **Página:** https://elvergalarga.tailea9178.ts.net:10000
- **Usuario:** `USUARIO`
- **Contraseña:** `CONTRASEÑA`

**Para instalar:**

1. Entra a la página e inicia sesión con tu usuario y contraseña.
2. Abre **Rsoto95/latam-smash-club** y pulsa **Code → Download ZIP**.
3. Descomprime el ZIP en una carpeta nueva (por ejemplo `D:\SSBU`).
4. Abre **`Install SSBU.bat`**. La primera vez te pide **tu usuario y contraseña**: escríbelos una sola vez.
5. Sigue el instalador. Cuando termine, juega con **`Play SSBU.bat`**. Se actualiza solo.

En el juego, **F1 → About** muestra tu usuario y contraseña por si los olvidas. No los enseñes en stream.

---

## Para el admin

Crear una persona nueva (en la mini PC):

```sh
cd ~/Proyectos/gitea
PW=$(openssl rand -base64 12 | tr -d '/+=')
docker exec -u git gitea gitea admin user create --username USUARIO --password "$PW" \
    --email USUARIO@noreply.local --must-change-password=false
TOK=$(grep ^token= admin.secret | cut -d= -f2)
curl -s -X PUT -H "Authorization: token $TOK" -H "Content-Type: application/json" -d '{"permission":"read"}' \
    http://127.0.0.1:3300/api/v1/repos/Rsoto95/latam-smash-club/collaborators/USUARIO
echo "contraseña: $PW"
```

Sacar a alguien: `docker exec -u git gitea gitea admin user change-password ...` o, mejor, en la página:
**Site Administration → User Accounts → (usuario) → Edit → Disable sign-in**. Su juego deja de actualizarse.

Los amigos que **ya tenían el juego** reciben su usuario solos (servicio `gitea-alta`, `tools/net/alta.py`). Las copias
que no estaban en la lista quedan en `~/Proyectos/gitea/alta/pendientes.json`.

## Invitaciones de miembros (2026-12-10)

Ahora los miembros traen gente solos: en el juego, **Tienda → Y** o **F1 → Online → Invite a friend** crea un enlace
`https://elvergalarga.tailea9178.ts.net:10000/alta/unirse/<código>?de=<miembro>`. Quien lo abre recibe su usuario, su
contraseña, la descarga del ZIP (un solo uso) y los pasos; el enlace no vuelve a servir. El código lo firma el lobby y lo
revisa `gitea-alta` con el mismo secreto (`/etc/ssbu-club-invite.key` en Oracle, `~/Proyectos/gitea/alta/club_invite.secret`
aquí). Quién invitó a quién: `~/Proyectos/gitea/alta/invitados.json` y la tabla `club_invites` del lobby. Reglas y premio
(500 + 500 SotoCoins a las 10 ranked del invitado): `tools/net/shop.py` (`INV_*`).

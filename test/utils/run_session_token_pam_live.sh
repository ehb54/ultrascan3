#!/usr/bin/env bash
# Run SessionTokenPamLive, server account sign-in, against a throwaway MariaDB
# with PAM, removed on exit. Nothing is downloaded: the image must already be
# present and have the auth_pam plugin and pam_unix.
#
#   US3_SQL_REPO=/path/to/us3_sql US3_SQL_REF=<ref with the session procedures> \
#     test/utils/run_session_token_pam_live.sh
#
# Optional: US3_SQL_REF (origin/main), US3_PAM_IMAGE (lims-mariadb-pam:10.3), US3_BUILD_DIR.
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
build=${US3_BUILD_DIR:-$root/build/macos-release-qt6}
repo=${US3_SQL_REPO:?set US3_SQL_REPO to a us3_sql clone}
ref=${US3_SQL_REF:-origin/main}
image=${US3_PAM_IMAGE:-lims-mariadb-pam:10.3}

test_bin=$(find "$build" -type f -name test_us_utils_db -perm -u+x | head -1)
[[ -n $test_bin ]] || { echo "Build first: scripts/build.sh TEST" >&2; exit 1; }

work=$(mktemp -d)
name=us3-token-pam-live-$$
cleanup() {
  docker rm -f -v "$name" >/dev/null 2>&1 || true
  rm -rf "$work"
}
trap cleanup EXIT

mkdir "$work/sql" "$work/certs"
git -C "$repo" archive "$ref" | tar -x -C "$work/sql"
echo "Schema: us3_sql $(git -C "$repo" rev-parse --short "$ref"), server image $image"

(
  cd "$work/certs"
  openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj "/CN=us3 test CA" -keyout ca-key.pem -out ca.pem
  openssl req -newkey rsa:2048 -nodes -subj "/CN=127.0.0.1" -keyout key.pem -out server.csr
  openssl x509 -req -days 2 -in server.csr -CA ca.pem -CAkey ca-key.pem -CAcreateserial -out cert.pem
  chmod 644 ./*.pem
) >/dev/null 2>&1
chmod 755 "$work" "$work/certs" "$work/sql"

database=uslims3_tokenpam
root_pw=$(openssl rand -hex 12)
shared_pw=$(openssl rand -hex 12)
admin_pw=$(openssl rand -hex 12)
pam_user=us3pamtester
pam_pw=$(openssl rand -hex 12)

# The general log lets the test see what the desktop actually sends.
docker run -d --pull=never --name "$name" -p 127.0.0.1::3306 \
  -e MARIADB_ROOT_PASSWORD="$root_pw" -e MARIADB_DATABASE="$database" \
  -v "$work/certs:/certs:ro" -v "$work/sql:/sql:ro" \
  "$image" --ssl-ca=/certs/ca.pem --ssl-cert=/certs/cert.pem --ssl-key=/certs/key.pem \
  --general-log=1 --log-output=TABLE --plugin-load-add=auth_pam >/dev/null

# The person's server account, which the server checks through PAM.
docker exec "$name" sh -c "useradd -M $pam_user && echo '$pam_user:$pam_pw' | chpasswd && \
  printf 'auth required pam_unix.so\naccount required pam_unix.so\n' > /etc/pam.d/mariadb"

# Images before MariaDB 10.4 name the client mysql.
client=mariadb
docker exec "$name" sh -c 'command -v mariadb' >/dev/null || client=mysql
sql() { docker exec -i -w /sql -e MYSQL_PWD="$root_pw" "$name" "$client" -uroot "$@"; }

for _ in $(seq 60); do
  sql -h127.0.0.1 --protocol=tcp -e 'SELECT 1' >/dev/null 2>&1 && break
  sleep 1
done

sql "$database" <"$work/sql/us3.sql" >/dev/null
sql "$database" <"$work/sql/us3_procedures.sql" >/dev/null

# Cut over: the desktop account can only run procedures, and the person's own
# account only what starting a session and signing need.
sql "$database" <<SQL
CREATE USER 'us3php'@'%' IDENTIFIED BY '$shared_pw';
GRANT EXECUTE ON $database.* TO 'us3php'@'%';
CREATE USER '$pam_user'@'%' IDENTIFIED VIA pam USING 'mariadb';
GRANT EXECUTE ON PROCEDURE $database.create_session_pam TO '$pam_user'@'%';
GRANT EXECUTE ON PROCEDURE $database.confirm_pam_signature TO '$pam_user'@'%';
GRANT EXECUTE ON PROCEDURE $database.server_capabilities TO '$pam_user'@'%';
CREATE USER 'testadmin'@'%' IDENTIFIED BY '$admin_pw';
GRANT ALL ON $database.* TO 'testadmin'@'%';
GRANT SELECT ON mysql.general_log TO 'testadmin'@'%';
INSERT INTO people
 (personGUID, fname, lname, email, password, activated, userlevel, gmpReviewerRole, userNamePAM, authenticatePAM)
VALUES
 ('cccccccc-0000-0000-0000-000000000003', 'Test', 'Admin', 'admin@example.invalid', MD5('$admin_pw'), 1, 4, 'NONE', 'testperson', 0),
 ('dddddddd-0000-0000-0000-000000000004', 'Pat', 'Pam', 'pat@example.invalid', MD5(UUID()), 1, 2, 'NONE', '$pam_user', 1);
INSERT INTO authSetting (name, value) VALUES ('procedure_only', '1');
SQL

port=$(docker port "$name" 3306/tcp | head -1 | sed 's/.*://')
export US3_TOKEN_DB_HOST=127.0.0.1:$port US3_TOKEN_DB_NAME=$database
export US3_TOKEN_SHARED_USER=us3php US3_TOKEN_SHARED_PASSWORD=$shared_pw
export US3_TOKEN_ADMIN_USER=testadmin US3_TOKEN_ADMIN_PASSWORD=$admin_pw
export US3_TOKEN_PAM_USER=$pam_user US3_TOKEN_PAM_PASSWORD=$pam_pw

"$test_bin" --gtest_filter='SessionTokenPamLive.*' </dev/null

#!/usr/bin/env bash
# Run test_us_buffer_auth_live against a throwaway MariaDB container, which is
# removed on exit. Nothing is downloaded: the image must already be present.
#
#   US3_SQL_REPO=/path/to/us3_sql test/gui/run_buffer_auth_live.sh [--manual [ALICE_LEVEL]]
#
# --manual opens the panel to try by hand instead (Alice's level, default 2).
# Optional: US3_SQL_REF (origin/main), US3_DB_IMAGE (mariadb:10.11),
# US3_BUILD_DIR (build/macos-release-qt6).
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
build=${US3_BUILD_DIR:-$root/build/macos-release-qt6}
repo=${US3_SQL_REPO:?set US3_SQL_REPO to a us3_sql clone}
ref=${US3_SQL_REF:-origin/main}
image=${US3_DB_IMAGE:-mariadb:10.11}

manual=0
level=2
if [[ ${1:-} == --manual ]]; then
  manual=1
  level=${2:-2}
fi

test_bin=$(find "$build" -type f -name test_us_buffer_auth_live -perm -u+x | head -1)
[[ -n $test_bin ]] || { echo "Build first: scripts/build.sh TEST" >&2; exit 1; }

work=$(mktemp -d)
name=us3-auth-live-$$
cleanup() {
  docker rm -f -v "$name" >/dev/null 2>&1 || true
  rm -rf "$work"
}
trap cleanup EXIT

mkdir "$work/sql" "$work/certs" "$work/app" "$work/app/bin"
# A save rewrites <app>/etc/bufferComponents.xml, and the build tree's etc is a
# link into the source, so run a copy of the test beside its own etc.
cp -R "$root/etc" "$work/app/etc"
cp "$test_bin" "$work/app/bin/"
test_bin=$work/app/bin/$(basename "$test_bin")
git -C "$repo" archive "$ref" | tar -x -C "$work/sql"
echo "Schema: us3_sql $(git -C "$repo" rev-parse --short "$ref"), server image $image"

# US_DB2 always connects over TLS.
(
  cd "$work/certs"
  openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj "/CN=us3 test CA" -keyout ca-key.pem -out ca.pem
  openssl req -newkey rsa:2048 -nodes -subj "/CN=127.0.0.1" -keyout key.pem -out server.csr
  openssl x509 -req -days 2 -in server.csr -CA ca.pem -CAkey ca-key.pem -CAcreateserial -out cert.pem
  chmod 644 ./*.pem
) >/dev/null 2>&1
chmod 755 "$work" "$work/certs" "$work/sql"

database=uslims3_authtest
root_pw=$(openssl rand -hex 12)
account_pw=$(openssl rand -hex 12)
admin_pw=$(openssl rand -hex 12)

docker run -d --pull=never --name "$name" -p 127.0.0.1::3306 \
  -e MARIADB_ROOT_PASSWORD="$root_pw" -e MARIADB_DATABASE="$database" \
  -v "$work/certs:/certs:ro" -v "$work/sql:/sql:ro" \
  "$image" --ssl-ca=/certs/ca.pem --ssl-cert=/certs/cert.pem --ssl-key=/certs/key.pem >/dev/null

sql() { docker exec -i -w /sql -e MYSQL_PWD="$root_pw" "$name" mariadb -uroot "$@"; }

# The image's setup server does not listen on TCP; wait for the real one.
for _ in $(seq 60); do
  sql -h127.0.0.1 --protocol=tcp -e 'SELECT 1' >/dev/null 2>&1 && break
  sleep 1
done

sql "$database" < "$work/sql/us3.sql" >/dev/null
sql "$database" < "$work/sql/us3_procedures.sql" >/dev/null

# The profile's database account can only run procedures, as on a real LIMS.
# The admin account is the test's own, to set levels and count rows.
sql "$database" <<SQL
CREATE USER 'us3php'@'%' IDENTIFIED BY '$account_pw';
GRANT EXECUTE ON $database.* TO 'us3php'@'%';
CREATE USER 'testadmin'@'%' IDENTIFIED BY '$admin_pw';
GRANT ALL ON $database.* TO 'testadmin'@'%';
INSERT INTO people (personGUID, fname, lname, email, password, activated, userlevel, gmpReviewerRole, userNamePAM) VALUES
 ('aaaaaaaa-0000-0000-0000-000000000001', 'Alice', 'Signedin', 'alice@example.invalid', MD5('synthetic-person-password'), 1, 2, 'NONE', 'alice'),
 ('bbbbbbbb-0000-0000-0000-000000000002', 'Bob', 'Selected', 'bob@example.invalid', MD5('synthetic-person-password'), 1, 0, 'NONE', 'bob'),
 ('cccccccc-0000-0000-0000-000000000003', 'Test', 'Admin', 'admin@example.invalid', MD5('synthetic-person-password'), 1, 4, 'NONE', 'testperson');
SQL

port=$(docker port "$name" 3306/tcp | head -1 | sed 's/.*://')
export US3_AUTH_LIVE_DB_HOST=127.0.0.1:$port
export US3_AUTH_LIVE_DB_NAME=$database
export US3_AUTH_LIVE_DB_USER=us3php
export US3_AUTH_LIVE_DB_PASSWORD=$account_pw
export US3_AUTH_LIVE_ADMIN_USER=testadmin
export US3_AUTH_LIVE_ADMIN_PASSWORD=$admin_pw

if [[ $manual == 1 ]]; then
  export US3_AUTH_LIVE_MANUAL=1 US3_AUTH_LIVE_ALICE_LEVEL=$level
  export QTEST_FUNCTION_TIMEOUT=3600000
  [[ $(uname) == Darwin ]] && export QT_QPA_PLATFORM=${QT_QPA_PLATFORM:-cocoa}
  "$test_bin" tryItByHand
  echo "Components saved in this session:"
  sql "$database" -e "SELECT bufferComponentID, description FROM bufferComponent ORDER BY bufferComponentID DESC LIMIT 3"
else
  "$test_bin"
fi

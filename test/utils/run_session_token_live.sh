#!/usr/bin/env bash
# Run SessionTokenLive against a throwaway MariaDB, removed on exit. Nothing is downloaded: the image must
# already be present.
#
#   US3_SQL_REPO=/path/to/us3_sql US3_SQL_REF=<ref with the session procedures> \
#     test/utils/run_session_token_live.sh
#
# Optional: US3_SQL_REF (origin/main), US3_SQL_BASE_REF, US3_DB_IMAGE (mariadb:10.11), US3_BUILD_DIR.
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
build=${US3_BUILD_DIR:-$root/build/macos-release-qt6}
repo=${US3_SQL_REPO:?set US3_SQL_REPO to a us3_sql clone}
ref=${US3_SQL_REF:-origin/main}
image=${US3_DB_IMAGE:-mariadb:10.11}

test_bin=$(find "$build" -type f -name test_us_utils_db -perm -u+x | head -1)
[[ -n $test_bin ]] || { echo "Build first: scripts/build.sh TEST" >&2; exit 1; }

work=$(mktemp -d)
name=us3-token-live-$$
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

database=uslims3_tokentest
root_pw=$(openssl rand -hex 12)
shared_pw=$(openssl rand -hex 12)
admin_pw=$(openssl rand -hex 12)
service_pw=$(openssl rand -hex 12)
alice_pw=$(openssl rand -hex 12)
bob_pw=$(openssl rand -hex 12)

# The general log lets the test see what the desktop actually sends.
docker run -d --pull=never --name "$name" -p 127.0.0.1::3306 \
  -e MARIADB_ROOT_PASSWORD="$root_pw" -e MARIADB_DATABASE="$database" \
  -v "$work/certs:/certs:ro" -v "$work/sql:/sql:ro" \
  "$image" --ssl-ca=/certs/ca.pem --ssl-cert=/certs/cert.pem --ssl-key=/certs/key.pem \
  --general-log=1 --log-output=TABLE >/dev/null

# Images before MariaDB 10.4 name the client mysql.
client=mariadb
docker exec "$name" sh -c 'command -v mariadb' >/dev/null || client=mysql
sql() { docker exec -i -w /sql -e MYSQL_PWD="$root_pw" "$name" "$client" -uroot "$@"; }

for _ in $(seq 60); do
  sql -h127.0.0.1 --protocol=tcp -e 'SELECT 1' >/dev/null 2>&1 && break
  sleep 1
done

# With US3_SQL_BASE_REF, install that release first and upgrade it the way a
# site does, by loading only the new procedures over it.
if [[ -n ${US3_SQL_BASE_REF:-} ]]; then
  mkdir "$work/sql/base"
  git -C "$repo" archive "$US3_SQL_BASE_REF" | tar -x -C "$work/sql/base"
  chmod -R a+rX "$work/sql/base"
  echo "Upgrading from us3_sql $(git -C "$repo" rev-parse --short "$US3_SQL_BASE_REF")"
  for file in us3.sql us3_procedures.sql; do
    docker exec -i -w /sql/base -e MYSQL_PWD="$root_pw" "$name" "$client" -uroot "$database" <"$work/sql/base/$file" >/dev/null
  done
else
  sql "$database" <"$work/sql/us3.sql" >/dev/null
fi
sql "$database" <"$work/sql/us3_procedures.sql" >/dev/null

# Alice and Bob share one database login, which can only run procedures. The
# sign-in service has its own. Pat is flagged as a PAM person.
sql "$database" <<SQL
CREATE USER 'us3php'@'%' IDENTIFIED BY '$shared_pw';
GRANT EXECUTE ON $database.* TO 'us3php'@'%';
CREATE USER 'us3signin'@'%' IDENTIFIED BY '$service_pw';
GRANT EXECUTE ON $database.* TO 'us3signin'@'%';
CREATE USER 'testadmin'@'%' IDENTIFIED BY '$admin_pw';
GRANT ALL ON $database.* TO 'testadmin'@'%';
GRANT SELECT ON mysql.general_log TO 'testadmin'@'%';
INSERT INTO people
 (personGUID, fname, lname, email, password, activated, userlevel, gmpReviewerRole, userNamePAM, authenticatePAM)
VALUES
 ('aaaaaaaa-0000-0000-0000-000000000001', 'Alice', 'Shared', 'alice@example.invalid', MD5('$alice_pw'), 1, 2, 'NONE', 'alice', 0),
 ('bbbbbbbb-0000-0000-0000-000000000002', 'Bob', 'Shared', 'bob@example.invalid', MD5('$bob_pw'), 1, 2, 'NONE', 'bob', 0),
 ('cccccccc-0000-0000-0000-000000000003', 'Test', 'Admin', 'admin@example.invalid', MD5('$admin_pw'), 1, 4, 'NONE', 'testperson', 0),
 ('dddddddd-0000-0000-0000-000000000004', 'Pat', 'Pam', 'pat@example.invalid', MD5(UUID()), 1, 2, 'NONE', 'pat', 1);
INSERT INTO authSessionIssuer (dbUser) VALUES ('us3signin');
SQL

port=$(docker port "$name" 3306/tcp | head -1 | sed 's/.*://')
export US3_TOKEN_DB_HOST=127.0.0.1:$port US3_TOKEN_DB_NAME=$database
export US3_TOKEN_SHARED_USER=us3php US3_TOKEN_SHARED_PASSWORD=$shared_pw
export US3_TOKEN_ADMIN_USER=testadmin US3_TOKEN_ADMIN_PASSWORD=$admin_pw
export US3_TOKEN_SERVICE_PASSWORD=$service_pw
export US3_TOKEN_ALICE_PASSWORD=$alice_pw US3_TOKEN_BOB_PASSWORD=$bob_pw

"$test_bin" --gtest_filter='SessionTokenLive.*' </dev/null

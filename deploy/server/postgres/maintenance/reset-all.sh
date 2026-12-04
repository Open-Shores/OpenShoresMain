#!/usr/bin/env bash
set -euo pipefail

script_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
schema_dir="$script_dir/../schema"
#
# Typical usage:
#  bash ./resetALL >resetLog 2>&1

# Login Database
	#dropdb auLogin
	#createdb -T template0 -O aumaster auLogin
	#psql auLogin -U aumaster -f initlogin.sql

	# Just reset unit ids in login database so all the login accounts don't have to be recreated.
	psql auLogin -U aumaster -c 'UPDATE g_PLayer SET idu=0;'

# Mail Database
	dropdb auMail
	createdb -T template0 -O aumaster auMail
	psql auMail -U aumaster -f "$schema_dir/initmail.sql"

# Universe Database
	dropdb auUniverse
	createdb -T template0 -O aumaster auUniverse
	psql auUniverse -U aumaster -f "$schema_dir/inituniverse.sql"
	psql auUniverse -U aumaster -f "$schema_dir/initstatic.sql"

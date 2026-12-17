"""Add defer_183_until_media

Revision ID: 21aca48b686d
Revises: 2b45fd748a4f
Create Date: 2026-12-17 09:49:00.911418

"""

# revision identifiers, used by Alembic.
revision = '21aca48b686d'
down_revision = '2b45fd748a4f'

from alembic import op
import sqlalchemy as sa
from sqlalchemy.dialects.postgresql import ENUM

AST_BOOL_NAME = 'ast_bool_values'
AST_BOOL_VALUES = [ '0', '1',
                    'off', 'on',
                    'false', 'true',
                    'no', 'yes' ]

def upgrade():
    ast_bool_values = ENUM(*AST_BOOL_VALUES, name=AST_BOOL_NAME, create_type=False)
    op.add_column('ps_endpoints', sa.Column('defer_183_until_media', ast_bool_values))

def downgrade():
    if op.get_context().bind.dialect.name == 'mssql':
        op.drop_constraint('ck_ps_endpoints_defer_183_until_media_ast_bool_values', 'ps_endpoints')
    op.drop_column('ps_endpoints', 'defer_183_until_media')

#pragma once

#include "expr.h"
#include <list>
#include <memory>
#include <utility>
#include <vector>

namespace xel
{

    class Stmt;
    class Expression;
    class Print;
    class Var;
    class Block;
    class If;
    class While;
    class Function;
    class Return;

    class StmtVisitor
    {
        public:
            virtual ~StmtVisitor() = default;

            virtual var visit_expression_stmt (const std::shared_ptr<Expression>& stmt) = 0;
            virtual var visit_print_stmt      (const std::shared_ptr<Print>&      stmt) = 0;
            virtual var visit_var_stmt        (const std::shared_ptr<Var>&        stmt) = 0;
            virtual var visit_block_stmt      (const std::shared_ptr<Block>&      stmt) = 0;
            virtual var visit_if_stmt         (const std::shared_ptr<If>&         stmt) = 0;
            virtual var visit_while_stmt      (const std::shared_ptr<While>&      stmt) = 0;
            virtual var visit_function_stmt   (const std::shared_ptr<Function>&   stmt) = 0;
            virtual var visit_return_stmt     (const std::shared_ptr<Return>&     stmt) = 0;
    };

    class Stmt
    {
        public:
            virtual ~Stmt() = default;
            virtual var accept(StmtVisitor* visitor) = 0;
    };

    class Expression : public Stmt, public std::enable_shared_from_this<Expression>
    {
        public:
            // Expression() = default;
            explicit Expression(std::shared_ptr<Expr> expression) :_expression(std::move(expression)) {}
            var accept(StmtVisitor* visitor) override;
        public:
            std::shared_ptr<Expr> _expression;
    };

    class Print : public Stmt, public std::enable_shared_from_this<Print>
    {
        public:
            // Print() = default;
            explicit Print(std::shared_ptr<Expr> expression) :_expression(std::move(expression)) {}
            var accept(StmtVisitor* visitor) override;
        public:
            std::shared_ptr<Expr> _expression;
    };

    class Var : public Stmt, public std::enable_shared_from_this<Var>
    {
        public:
            // Var() = default;
            explicit Var(Token name, std::shared_ptr<Expr> initializer) :_name(std::move(name)), _initializer(std::move(initializer)) {}
            var accept(StmtVisitor* visitor) override;
        public:
            Token _name;
            std::shared_ptr<Expr> _initializer;
    };

    class Block : public Stmt, public std::enable_shared_from_this<Block>
    {
        public:
            // Block() = default;
            explicit Block(std::list<std::shared_ptr<Stmt>> statements) :_statements(std::move(statements)) {}
            var accept(StmtVisitor* visitor) override;
        public:
            std::list<std::shared_ptr<Stmt>> _statements;
    };

    class If : public Stmt, public std::enable_shared_from_this<If>
    {
        public:
            // If() = default;
            explicit If(std::shared_ptr<Expr> condition, std::shared_ptr<Stmt> then_branch, std::shared_ptr<Stmt> else_branch) :_condition(std::move(condition)), _then_branch(std::move(then_branch)), _else_branch(std::move(else_branch)) {}
            var accept(StmtVisitor* visitor) override;
        public:
            std::shared_ptr<Expr> _condition;
            std::shared_ptr<Stmt> _then_branch;
            std::shared_ptr<Stmt> _else_branch;
    };

    // while 语句
    class While : public Stmt, public std::enable_shared_from_this<While>
    {
        public:
            // While() = default;
            explicit While(std::shared_ptr<Expr> condition, std::shared_ptr<Stmt> body) :_condition(std::move(condition)), _body(std::move(body)) {}
            var accept(StmtVisitor* visitor) override;
        public:
            std::shared_ptr<Expr> _condition;
            std::shared_ptr<Stmt> _body;
    };

    // 函数
    class Function : public Stmt, public std::enable_shared_from_this<Function>
    {
        public:
            // Function() = default;
            explicit Function(Token name, std::vector<Token> parameters, std::list<std::shared_ptr<Stmt>> body) :_name(std::move(name)), _params(std::move(parameters)), _body(std::move(body)) {}
            var accept(StmtVisitor* visitor) override;
        public:
            Token _name;
            std::vector<Token> _params;
            std::list<std::shared_ptr<Stmt>> _body;
    };

    // 返回语句
    class Return : public Stmt, public std::enable_shared_from_this<Return>
    {
        public:
            explicit Return(Token keyword, std::shared_ptr<Expr> value) :_keyword(std::move(keyword)), _value(std::move(value)){}
            var accept(StmtVisitor* visitor) override;
        public:
            Token _keyword;
            std::shared_ptr<Expr> _value;
    };
}
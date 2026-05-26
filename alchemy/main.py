from database import SessionLocal, engine, Base
from models import Author, Post, Comment
from crud import *

# Как видите, мы импортируем все созданные ранее нами модули.
# Теперь напишем функцию main()
def main():
    # Создаем таблицы, если их нет (безопасно: если есть — ничего не меняет)
    Base.metadata.create_all(bind=engine)

    # Создаем сессию для работы с БД
    zaxxion = SessionLocal()

    try:
        print("Начинаем тестирование...\n")

        """
        # # 1. Создаем тестовых авторов
        print("Создаем авторов...")
        author1 = create_author(zaxxion, "Анна Петрова", "anna@example.com")
        author2 = create_author(zaxxion, "Иван Сидоров", "ivan@example.com")
        print(f"{author1.name} (id={author1.id})")
        print(f"{author2.name} (id={author2.id})\n")

        # # 2. Создаем посты для Анны
        print("Создаем посты...")
        post1 = create_post(zaxxion, "Первый пост", "Это содержание первого поста. Оно достаточно длинное.", author1.id, published=True)
        post2 = create_post(zaxxion, "Черновик", "Этот пост пока не опубликован.", author1.id, published=False)
        post3 = create_post(zaxxion, "Пост Ивана", "Текст от Ивана.", author2.id, published=True)
        print(f"{post1.title} (опубликован)")
        print(f"{post2.title} (черновик)")
        print(f"{post3.title} (опубликован)\n")

        # # 3. Добавляем комментарии к первому посту
        print("Добавляем комментарии...")
        add_comment(zaxxion, post1.id, "Читатель1", "Отличная статья, очень полезно!")
        add_comment(zaxxion, post1.id, "Читатель2", "Спасибо за материал, жду продолжения.")
        add_comment(zaxxion, post1.id, "Аноним", "Коротко.") # Этот комментарий тоже учтется
        print("3 комментария добавлены к первому посту\n")

        # # 4. Публикуем черновик
        print("Публикуем черновик...")
        success = update_post_status(zaxxion, post2.id, published=True)
        if success:
            print(f"{post2.title} теперь опубликован\n")

        # # 5. Выводим все опубликованные посты
        print("📂 Все опубликованные посты:")
        published = get_published_posts(zaxxion)
        for post in published:
            print(f"'{post.title}' - автор: {post.author.name}")
        print()
        """

        # # 6. Топ авторов по количеству постов
        print("🏆 Топ авторов по количеству постов:")
        top_authors = get_top_authors_by_posts(zaxxion, limit=3)
        for rank, (name, count) in enumerate(top_authors, 1):
            print(f"{rank}. {name}: {count} пост(ов)")
        print()

        # # 7. Проверка: поиск автора по email
        print("Поиск автора по email...")
        found = get_author_by_email(zaxxion, "anna@example.com")
        if found:
            print(f"Найдено: {found.name}")
        else:
            print("Автор не найден")


        print("--- Тестирование новых функций ---")

        found_author = get_author_by_name(zaxxion, "Анна Петрова")
        print(f"Поиск по имени (Анна Петрова): {found_author.name if found_author else 'Не найден'}")


        # create_authors_bulk(zaxxion, [
        #     {"name": "Сергей", "email": "serg@example.com"},
        #     {"name": "Мария", "email": "maria@example.com"}
        # ])
        # print("Добавлены авторы: Сергей и Мария")

        post1 = zaxxion.query(Post).first()
        if post1:
            post, comments = get_post_with_comments(zaxxion, post1.id)
            if post:
                print(f"Пост: '{post.title}', Комментариев: {len(comments)}")
                for comm in comments:
                    print(f"  - {comm.author_name}: {comm.text}")
        print()

    except Exception as e:
        print(f"Ошибка: {e}")
        zaxxion.rollback()
    finally:
        zaxxion.close()
        print("\nТестирование завершено. Сессия закрыта.")


if __name__ == "__main__":
    main()
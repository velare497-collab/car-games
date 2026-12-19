"""Збирач монет - Python-прототип (pygame). Основна гра - car_game.cpp."""
import random
import sys

import pygame

pygame.init()

SCREEN_WIDTH, SCREEN_HEIGHT, FPS = 1000, 600, 60
SPEED = 5
COIN_SPAWN_RATE = 0.02
MAX_OBSTACLES = 6
LIVES = 3
HIT_COOLDOWN = 60  # кадрів недоторканості після удару

WHITE = (255, 255, 255)
GREEN = (34, 139, 34)
RED = (220, 20, 60)
YELLOW = (255, 215, 0)
BLUE = (65, 105, 225)


class Car(pygame.sprite.Sprite):
    def __init__(self, x, y):
        super().__init__()
        self.image = pygame.Surface((50, 30))
        self.image.fill(RED)
        self.rect = self.image.get_rect(center=(x, y))
        self.vx = self.vy = 0

    def handle_input(self, keys):
        self.vx = (keys[pygame.K_RIGHT] or keys[pygame.K_d]) - (keys[pygame.K_LEFT] or keys[pygame.K_a])
        self.vy = (keys[pygame.K_DOWN] or keys[pygame.K_s]) - (keys[pygame.K_UP] or keys[pygame.K_w])
        if self.vx and self.vy:           # по діагоналі не швидше
            self.vx *= 0.7071
            self.vy *= 0.7071
        self.vx *= SPEED
        self.vy *= SPEED

    def update(self):
        self.rect.x += round(self.vx)
        self.rect.y += round(self.vy)
        self.rect.clamp_ip(pygame.Rect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT))


class Coin(pygame.sprite.Sprite):
    def __init__(self, x, y):
        super().__init__()
        self.image = pygame.Surface((20, 20), pygame.SRCALPHA)
        pygame.draw.circle(self.image, YELLOW, (10, 10), 10)
        pygame.draw.circle(self.image, (255, 200, 0), (10, 10), 10, 2)
        self.rect = self.image.get_rect(center=(x, y))
        self.age = 0

    def update(self):
        self.age += 1
        if self.age > 300:
            self.kill()


class Obstacle(pygame.sprite.Sprite):
    def __init__(self, x, y):
        super().__init__()
        self.image = pygame.Surface((40, 40))
        self.image.fill((128, 128, 128))
        pygame.draw.circle(self.image, (100, 100, 100), (20, 20), 20, 3)
        self.rect = self.image.get_rect(center=(x, y))


class Game:
    def __init__(self):
        self.screen = pygame.display.set_mode((SCREEN_WIDTH, SCREEN_HEIGHT))
        pygame.display.set_caption("Збирач Монет")
        self.clock = pygame.time.Clock()
        self.font_large = pygame.font.SysFont("dejavusans,arial", 40)
        self.font_small = pygame.font.SysFont("dejavusans,arial", 20)
        self.running = True
        self.reset()

    def reset(self):
        self.all_sprites = pygame.sprite.Group()
        self.coins = pygame.sprite.Group()
        self.obstacles = pygame.sprite.Group()
        self.car = Car(SCREEN_WIDTH // 2, SCREEN_HEIGHT // 2)
        self.all_sprites.add(self.car)
        self.score = 0
        self.lives = LIVES
        self.cooldown = 0
        self.game_over = False
        self.spawn_coin()
        for _ in range(3):
            self.spawn_obstacle()

    def _free_spot(self, margin, avoid_car=True):
        for _ in range(50):
            x = random.randint(margin, SCREEN_WIDTH - margin)
            y = random.randint(margin, SCREEN_HEIGHT - margin)
            if not avoid_car or abs(x - self.car.rect.centerx) + abs(y - self.car.rect.centery) > 150:
                return x, y
        return x, y

    def spawn_coin(self):
        coin = Coin(*self._free_spot(30, avoid_car=False))
        if not pygame.sprite.spritecollideany(coin, self.obstacles):
            self.all_sprites.add(coin)
            self.coins.add(coin)

    def spawn_obstacle(self):
        ob = Obstacle(*self._free_spot(50))     # не з'являється поруч з машиною
        self.all_sprites.add(ob)
        self.obstacles.add(ob)

    def handle_events(self):
        for event in pygame.event.get():
            if event.type == pygame.QUIT:
                self.running = False
            elif event.type == pygame.KEYDOWN:
                if event.key == pygame.K_ESCAPE:
                    self.running = False
                elif event.key == pygame.K_r and self.game_over:
                    self.reset()

    def update(self):
        if self.game_over:
            return
        self.car.handle_input(pygame.key.get_pressed())
        self.all_sprites.update()
        self.score += len(pygame.sprite.spritecollide(self.car, self.coins, True))
        if random.random() < COIN_SPAWN_RATE:
            self.spawn_coin()
        if self.score and self.score % 5 == 0 and len(self.obstacles) < min(MAX_OBSTACLES, 3 + self.score // 5):
            self.spawn_obstacle()
        if self.cooldown:
            self.cooldown -= 1
        elif pygame.sprite.spritecollideany(self.car, self.obstacles):   # одна втрата за удар, не кожен кадр
            self.lives -= 1
            self.cooldown = HIT_COOLDOWN
            if self.lives <= 0:
                self.game_over = True

    def draw(self):
        self.screen.fill(GREEN)
        for x in range(0, SCREEN_WIDTH, 50):
            pygame.draw.line(self.screen, (0, 100, 0), (x, 0), (x, SCREEN_HEIGHT))
        for y in range(0, SCREEN_HEIGHT, 50):
            pygame.draw.line(self.screen, (0, 100, 0), (0, y), (SCREEN_WIDTH, y))
        if not (self.cooldown and self.cooldown // 6 % 2):
            self.all_sprites.draw(self.screen)
        else:
            for s in self.all_sprites:
                if s is not self.car:
                    self.screen.blit(s.image, s.rect)
        label = self.font_large.render(f"Монети: {self.score}   Життя: {self.lives}", True, WHITE)
        bg = pygame.Surface((label.get_width() + 20, label.get_height() + 10))
        bg.fill(BLUE)
        self.screen.blit(bg, (10, 10))
        self.screen.blit(label, (20, 15))
        hint = self.font_small.render("Стрілки/WASD - рух | ESC - вихід", True, WHITE)
        self.screen.blit(hint, (SCREEN_WIDTH - hint.get_width() - 10, SCREEN_HEIGHT - 30))
        if self.game_over:
            over = self.font_large.render("Гру закінчено - натисни R", True, WHITE)
            self.screen.blit(over, over.get_rect(center=(SCREEN_WIDTH // 2, SCREEN_HEIGHT // 2)))
        pygame.display.flip()

    def run(self):
        while self.running:
            self.handle_events()
            self.update()
            self.draw()
            self.clock.tick(FPS)
        pygame.quit()
        sys.exit()


if __name__ == "__main__":
    Game().run()
